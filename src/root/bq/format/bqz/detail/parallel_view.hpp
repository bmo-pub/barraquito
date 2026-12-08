#pragma once

#include <bq/detail/parallel.hpp>
#include <bq/executor.hpp>
#include <bq/format/bqz/detail/frame.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace bq::format::bqz::detail {

// Spec "View", parallel: every block of `index` (built with `parallel = true`) decodes into its
// raw position in `raw` (`*index.total` bytes); the caller claims blocks from the same counter as
// the helpers. False when a block or checksum fails, or a block does not fill its place exactly:
// the caller then decodes the whole input serially, which reports the canonical error.
class parallel_view {
public:
    parallel_view(std::span<std::byte const> input, frame_index const& index) noexcept
        : input_(input), index_(index) {}

    // Spec "Threads": `min(threads', blocks)` for `view`.
    bq::detail::thread_plan plan(std::size_t threads) {
        if (threads == 1 || !index_.parallel || !index_.total || index_.block_count < 2 ||
            !places_fill(*index_.total)) {
            return {};
        }
        return bq::detail::plan_threads(threads, index_.block_count);
    }

    // After `plan` gave 2 threads or more.
    bool decode(std::byte* raw, bq::detail::thread_plan const& plan) {
        raw_ = raw;
        {
            bq::detail::parallel_call call(plan.executor.get(), plan.threads - 1);
            call.start([this, &call] {
                if (!call.revoked()) {
                    work();
                }
            });
            work();
            call.finish();
        }
        return !failed_.load(std::memory_order_relaxed) && content_checksums_match();
    }

private:
    // The raw size of each block: the block maximum, or what is left of its frame. False when
    // the blocks do not cover the content sizes exactly.
    bool places_fill(std::uint64_t total) {
        sizes_.reserve(index_.block_count);
        std::uint64_t sum = 0;
        for (auto const& block : index_.blocks) {
            auto const& frame = index_.frames[block.frame];
            auto const frame_end = *frame.raw_start + *frame.info.content_size;
            if (block.raw_start > frame_end) {
                return false;
            }
            auto const size = std::min<std::uint64_t>(frame.info.block_maximum,
                                                      frame_end - block.raw_start);
            sizes_.push_back(static_cast<std::size_t>(size));
            sum += size;
        }
        return sum == total;
    }

    void work() noexcept {
        for (;;) {
            if (failed_.load(std::memory_order_relaxed)) {
                return;
            }
            auto const at = next_.fetch_add(1, std::memory_order_relaxed);
            if (at >= index_.block_count) {
                return;
            }
            if (!decode_block_at(at)) {
                failed_.store(true, std::memory_order_relaxed);
            }
        }
    }

    bool decode_block_at(std::size_t at) const noexcept {
        auto const& block = index_.blocks[at];
        auto const size = sizes_[at];
        auto const decoded =
            decode_frame_block(index_.frames[block.frame].info, block.header, block.data,
                               block.stored, raw_ + block.raw_start, size);
        return decoded && *decoded == size;
    }

    bool content_checksums_match() const {
        for (auto const& frame : index_.frames) {
            if (frame.info.content_checksum()) {
                std::span<std::byte const> const raw(raw_ + *frame.raw_start,
                                                     static_cast<std::size_t>(*frame.info.content_size));
                if (xxh32(raw) != load_u32(input_.data() + frame.end_mark + 4)) {
                    return false;
                }
            }
        }
        return true;
    }

    std::span<std::byte const> input_;
    frame_index const& index_;
    std::vector<std::size_t> sizes_;
    std::byte* raw_ = nullptr;
    std::atomic<std::size_t> next_ = 0;
    std::atomic<bool> failed_ = false;
};

} // namespace bq::format::bqz::detail
