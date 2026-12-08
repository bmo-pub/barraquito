#pragma once

#include <bq/detail/parallel.hpp>
#include <bq/executor.hpp>
#include <bq/format/bqz/detail/block_feed.hpp>
#include <bq/format/bqz/detail/frame.hpp>
#include <bq/format/bqz/detail/frame_reader.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <span>

namespace bq::format::bqz::detail {

inline constexpr std::size_t max_read_threads = 4;

// Spec "Threads": `min(threads', 4, blocks)` for `read`. Serial for linked blocks or a missing
// content size. `index` is built with `parallel = true`.
inline bq::detail::thread_plan read_threads(std::size_t threads, frame_index const& index) {
    if (!index.parallel || !index.total) {
        return {};
    }
    return bq::detail::plan_threads(threads, std::min(max_read_threads, index.block_count));
}

// Spec "Threads in read": the block feed of a parallel read. Helpers decode blocks ahead into a
// ring of `2 × threads` slots `[gap | block maximum]`; the parser takes the blocks in order
// through `reader` for the size and content checks, and decodes a block itself when no helper
// has claimed it.
class parallel_feed {
public:
    static constexpr std::size_t gap = raw_window::gap;

    parallel_feed(frame_reader& reader, frame_index const& index, executor* executor,
                  std::size_t threads)
        : reader_(reader), index_(index), total_(static_cast<std::size_t>(*index.total)),
          slot_size_(gap + index.largest_block_maximum), slots_(2 * threads),
          ring_(new std::byte[slots_ * slot_size_]), results_(new result[slots_]),
          window_(area(0)), call_(executor, threads - 1) {
        call_.start([this] { help(); });
    }

    parallel_feed(parallel_feed const&) = delete;
    parallel_feed& operator=(parallel_feed const&) = delete;

    // `call_` (the last member) then revokes the jobs and waits for the running ones.
    ~parallel_feed() { close(); }

    // Stops the helpers and waits for them.
    void finish() {
        close();
        call_.finish();
    }

    std::uint8_t const* first() const noexcept { return area(0); }
    std::uint8_t const* last() const noexcept { return area(0); }

    bool refill(std::uint8_t const*& at, std::uint8_t const*& end, std::size_t need) {
        while (static_cast<std::size_t>(end - at) < need) {
            auto const block = take();
            if (!block) {
                return false;
            }
            auto* const data = area(taken_ - 1);
            bool const kept = window_.keep_tail(at, end, data);
            window_.join(at, end, kept, data, block->size());
            release(taken_ - 1);
        }
        return true;
    }

    std::size_t remaining(std::uint8_t const* at, std::uint8_t const*) const noexcept {
        return total_ - offset(at);
    }

    std::size_t offset(std::uint8_t const* at) const noexcept { return window_.offset(at); }

    // A long Payload: the window's bytes, then the blocks' bytes, copied out of the ring.
    bool payload_fill(std::byte* to, std::size_t length, std::uint8_t const*& at,
                      std::uint8_t const*& end) {
        auto const have = window_.take_all(to, at, end);
        to += have;
        auto rest = length - have;
        while (rest != 0) {
            auto const start = reader_.raw_size();
            auto const block = take();
            if (!block) {
                return false;
            }
            auto const taken = std::min(block->size(), rest);
            if (taken != 0) {
                std::memcpy(to, block->data(), taken);
            }
            to += taken;
            rest -= taken;
            window_.resume(at, end, area(taken_ - 1), start, taken, block->size());
            release(taken_ - 1);
        }
        return true;
    }

private:
    static constexpr std::size_t closed_bit = 1;
    // A helper waiting for a free slot spins less than the parser: the parser is the slow side.
    static constexpr std::chrono::microseconds helper_spin{100};

    // A decoded block, or where it failed.
    struct result {
        std::atomic<std::size_t> ready = 0; // block number + 1
        std::size_t size = 0;
        std::optional<frame_error> error;
    };

    std::uint8_t* area(std::size_t block) const noexcept {
        return reinterpret_cast<std::uint8_t*>(ring_.get()) + (block % slots_) * slot_size_ + gap;
    }

    // The next raw block, in input order; nothing at the end of the input or on an error.
    std::optional<std::span<std::byte const>> take() {
        if (!reader_.next()) {
            return std::nullopt;
        }
        auto const block = taken_++;
        auto& slot = results_[block % slots_];
        auto const ready = block + 1;
        if (slot.ready.load(std::memory_order_acquire) != ready) {
            auto unclaimed = block;
            if (next_.compare_exchange_strong(unclaimed, block + 1, std::memory_order_relaxed)) {
                decode(block);
            } else {
                for (auto seen = slot.ready.load(std::memory_order_acquire); seen != ready;) {
                    seen = bq::detail::wait_while_equal(slot.ready, seen);
                }
            }
        }
        if (slot.error) {
            reader_.reject(*slot.error);
            return std::nullopt;
        }
        auto const raw = std::span<std::byte const>(reinterpret_cast<std::byte*>(area(block)),
                                                    slot.size);
        if (!reader_.accept(raw)) {
            return std::nullopt;
        }
        return raw;
    }

    // The parser no longer needs the slots of the blocks before `block`.
    void release(std::size_t block) noexcept {
        passed_.store(block << 1, std::memory_order_release);
        passed_.notify_all();
    }

    void close() noexcept {
        passed_.fetch_or(closed_bit, std::memory_order_release);
        passed_.notify_all();
    }

    // A helper: claims the next block when its slot is free.
    void help() noexcept {
        auto const blocks = index_.block_count;
        for (;;) {
            auto const passed = passed_.load(std::memory_order_acquire);
            if ((passed & closed_bit) != 0) {
                return;
            }
            auto block = next_.load(std::memory_order_relaxed);
            if (block >= blocks) {
                return;
            }
            if (block >= (passed >> 1) + slots_) {
                bq::detail::wait_while_equal(passed_, passed, helper_spin);
                continue;
            }
            if (next_.compare_exchange_weak(block, block + 1, std::memory_order_relaxed)) {
                decode(block);
                results_[block % slots_].ready.notify_all();
            }
        }
    }

    // Spec "Checksums": the thread that decodes a block checks its block checksum first.
    void decode(std::size_t number) noexcept {
        auto const& block = index_.blocks[number];
        auto const& frame = index_.frames[block.frame].info;
        auto& slot = results_[number % slots_];
        auto const decoded =
            decode_frame_block(frame, block.header, block.data, block.stored,
                               reinterpret_cast<std::byte*>(area(number)), frame.block_maximum);
        if (decoded) {
            slot.size = *decoded;
            slot.error.reset();
        } else {
            slot.error = decoded.error();
        }
        slot.ready.store(number + 1, std::memory_order_release);
    }

    frame_reader& reader_;
    frame_index const& index_;
    std::size_t total_;
    std::size_t slot_size_;
    std::size_t slots_;
    std::unique_ptr<std::byte[]> ring_;
    std::unique_ptr<result[]> results_;
    raw_window window_;
    std::size_t taken_ = 0;
    std::atomic<std::size_t> next_ = 0;   // the next block to claim
    std::atomic<std::size_t> passed_ = 0; // blocks the parser passed << 1 | closed_bit
    bq::detail::parallel_call call_;
};

} // namespace bq::format::bqz::detail
