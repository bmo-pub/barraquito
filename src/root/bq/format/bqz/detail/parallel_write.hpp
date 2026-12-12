#pragma once

#include <bq/detail/parallel.hpp>
#include <bq/executor.hpp>
#include <bq/format/bqz/detail/compressing_sink.hpp>
#include <bq/format/bqz/detail/lz4.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace bq::format::bqz::detail {

inline bq::detail::thread_plan write_threads(std::size_t threads, std::uint64_t raw_size,
                                             std::size_t block_size) {
    auto const blocks = raw_size / block_size + (raw_size % block_size != 0 ? 1 : 0);
    return bq::detail::plan_threads(threads, blocks);
}

// The Sink of `compressing_sink`, with the blocks compressed by `threads - 1` helpers. The caller
// fills raw blocks into a ring of 2 slots per thread and puts the compressed blocks into the outer
// Sink in order; when the ring is full, it compresses the oldest unclaimed block itself. The bytes
// are those of `compressing_sink`.
template <class Sink>
class parallel_compressing_sink {
public:
    parallel_compressing_sink(Sink& outer, std::size_t block_size, int acceleration,
                              executor* executor, std::size_t threads, bool content_checksum)
        : outer_(outer), block_size_(block_size), acceleration_(acceleration),
          compressed_capacity_(compress_bound(block_size)), ring_size_(2 * threads),
          ring_(std::make_unique<slot[]>(ring_size_)), compressor_(std::make_unique<compressor>()),
          call_(executor, threads - 1) {
        for (std::size_t i = 0; i < ring_size_; ++i) {
            ring_[i].raw = std::make_unique_for_overwrite<std::byte[]>(block_size);
            ring_[i].compressed = std::make_unique_for_overwrite<std::byte[]>(compressed_capacity_);
        }
        if (content_checksum) {
            content_.emplace();
        }
        call_.start([this] { help(); });
    }

    parallel_compressing_sink(parallel_compressing_sink const&) = delete;
    parallel_compressing_sink& operator=(parallel_compressing_sink const&) = delete;

    // Stops the helpers; the parallel call waits for the ones that run.
    ~parallel_compressing_sink() { close(); }

    bool put(std::uint8_t byte) {
        if (used_ == block_size_ && !publish()) {
            return false;
        }
        filling().raw[used_++] = static_cast<std::byte>(byte);
        ++written_;
        return true;
    }

    bool put_bytes(std::string_view bytes) {
        while (!bytes.empty()) {
            if (used_ == block_size_ && !publish()) {
                return false;
            }
            auto const count = std::min(bytes.size(), block_size_ - used_);
            std::memcpy(filling().raw.get() + used_, bytes.data(), count);
            used_ += count;
            written_ += count;
            bytes.remove_prefix(count);
        }
        return true;
    }

    std::size_t written() const noexcept { return written_; }

    // Puts the last blocks and the frame end. Rethrows the first exception of a helper.
    bool finish() {
        if (used_ != 0) {
            publish_block();
        }
        while (put_ < published()) {
            if (!put_oldest()) {
                return false;
            }
        }
        if (!put_end_to(outer_, content_)) {
            return false;
        }
        close();
        call_.finish();
        return true;
    }

private:
    static constexpr std::uint64_t closed_bit = std::uint64_t{1} << 63;

    struct slot {
        std::unique_ptr<std::byte[]> raw;
        std::unique_ptr<std::byte[]> compressed;
        std::size_t raw_size = 0;
        std::size_t compressed_size = 0;
        // The block number + 1 of the last block compressed in this slot.
        std::atomic<std::uint64_t> done = 0;
    };

    slot& slot_of(std::uint64_t block) const noexcept { return ring_[block % ring_size_]; }

    slot& filling() const noexcept { return slot_of(published()); }

    std::uint64_t published() const noexcept {
        return state_.load(std::memory_order_relaxed) & ~closed_bit;
    }

    // Hands the full block to the helpers and makes room for the next one.
    bool publish() {
        publish_block();
        while (put_ < published() &&
               slot_of(put_).done.load(std::memory_order_acquire) == put_ + 1) {
            if (!put_block_of(put_)) {
                return false;
            }
        }
        return published() - put_ < ring_size_ || put_oldest();
    }

    void publish_block() {
        filling().raw_size = used_;
        if (content_) {
            content_->update(std::span<std::byte const>(filling().raw.get(), used_));
        }
        used_ = 0;
        state_.fetch_add(1, std::memory_order_release);
        state_.notify_one();
    }

    // Waits for the oldest block not yet put, compressing unclaimed blocks meanwhile.
    bool put_oldest() {
        auto& oldest = slot_of(put_);
        for (;;) {
            auto const done = oldest.done.load(std::memory_order_acquire);
            if (done == put_ + 1) {
                break;
            }
            if (!compress_next(*compressor_)) {
                oldest.done.wait(done, std::memory_order_acquire);
            }
        }
        return put_block_of(put_);
    }

    bool put_block_of(std::uint64_t block) {
        auto const& done = slot_of(block);
        ++put_;
        return put_block_to(outer_, {done.raw.get(), done.raw_size}, done.compressed.get(),
                            done.compressed_size);
    }

    // False when every published block is claimed.
    bool compress_next(compressor& compressor) noexcept {
        auto const published = state_.load(std::memory_order_acquire) & ~closed_bit;
        auto block = claimed_.load(std::memory_order_relaxed);
        do {
            if (block >= published) {
                return false;
            }
        } while (!claimed_.compare_exchange_weak(block, block + 1, std::memory_order_relaxed));
        auto& target = slot_of(block);
        target.compressed_size =
            compress_block(compressor, {target.raw.get(), target.raw_size}, target.compressed.get(),
                           compressed_capacity_, acceleration_);
        target.done.store(block + 1, std::memory_order_release);
        target.done.notify_one();
        return true;
    }

    void help() {
        auto const own = std::make_unique<compressor>();
        for (;;) {
            auto const state = state_.load(std::memory_order_acquire);
            if ((state & closed_bit) != 0) {
                return;
            }
            if (!compress_next(*own)) {
                state_.wait(state, std::memory_order_acquire);
            }
        }
    }

    void close() noexcept {
        state_.fetch_or(closed_bit, std::memory_order_release);
        state_.notify_all();
    }

    Sink& outer_;
    std::size_t block_size_;
    int acceleration_;
    std::size_t compressed_capacity_;
    std::size_t ring_size_;
    std::unique_ptr<slot[]> ring_;
    std::unique_ptr<compressor> compressor_;
    std::optional<xxh32_state> content_;
    std::size_t used_ = 0;
    std::size_t written_ = 0;
    std::uint64_t put_ = 0;
    // Published blocks, and `closed_bit` once the helpers are to stop.
    std::atomic<std::uint64_t> state_ = 0;
    std::atomic<std::uint64_t> claimed_ = 0;
    bq::detail::parallel_call call_;
};

} // namespace bq::format::bqz::detail
