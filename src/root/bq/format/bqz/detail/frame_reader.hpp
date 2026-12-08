#pragma once

#include <bq/format/bqz/detail/frame.hpp>
#include <bq/format/bqz/detail/lz4.hpp>
#include <bq/format/bqz/error.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace bq::format::bqz::detail {

// Spec "Serial frame reader": yields the raw blocks of all data frames in order.
class frame_reader {
public:
    static constexpr std::size_t history_size = 64 * 1024;

    frame_reader(std::span<std::byte const> input, std::size_t max_size) noexcept
        : walker_(input), max_size_(max_size) {}

    // Moves to the next data block; false at the end of the input or on an error.
    bool next() {
        for (;;) {
            switch (walker_.next()) {
            case frame_walker::event::frame:
                checksum_ = xxh32_state();
                frame_raw_ = 0;
                history_.clear();
                break;
            case frame_walker::event::block:
                return true;
            case frame_walker::event::frame_end: {
                auto const& frame = walker_.frame();
                if (frame.content_size && *frame.content_size != frame_raw_) {
                    return fail(read_errc::size_mismatch, walker_.end_mark());
                }
                if (frame.content_checksum() &&
                    checksum_.digest() != walker_.load(walker_.content_checksum())) {
                    return fail(read_errc::checksum_mismatch, walker_.content_checksum());
                }
                break;
            }
            case frame_walker::event::end:
                return false;
            case frame_walker::event::error:
                error_ = walker_.error();
                return false;
            }
        }
    }

    // The most bytes the current block can decode to.
    std::size_t bound() const noexcept {
        auto const& block = walker_.block();
        return block.stored ? block.data.size() : walker_.frame().block_maximum;
    }

    // Decodes the current block into `out`; nullopt on an error. A block that does not fit in
    // `capacity` fails with the code it would fail with in a large enough buffer.
    std::optional<std::size_t> decode(std::byte* out, std::size_t capacity) {
        capacity = std::min(capacity, bound());
        auto decoded = decode_current(out, capacity);
        if (!decoded && decoded.error().code == read_errc::bad_block && capacity < bound()) {
            std::unique_ptr<std::byte[]> const scratch(new std::byte[bound()]);
            if (auto const size = decode_current(scratch.get(), bound())) {
                return fail_overflow(*size);
            }
        }
        if (!decoded) {
            return fail_decode(decoded.error().code, decoded.error().offset);
        }
        return accept(std::span<std::byte const>(out, *decoded));
    }

    // The current block, decoded elsewhere (block checksum included) to `raw`.
    std::optional<std::size_t> accept(std::span<std::byte const> raw) {
        if (auto const failure = size_failure(raw.size())) {
            return fail_decode(failure->code, failure->offset);
        }
        auto const& frame = walker_.frame();
        if (frame.content_checksum()) {
            checksum_.update(raw);
        }
        if (frame.linked()) {
            remember(raw);
        }
        frame_raw_ += raw.size();
        raw_ += raw.size();
        return raw.size();
    }

    // The current block failed where it was decoded.
    void reject(frame_error const& error) noexcept { error_ = error; }

    std::optional<frame_error> const& error() const noexcept { return error_; }

    // Raw bytes decoded so far, across frames.
    std::size_t raw_size() const noexcept { return raw_; }

private:
    std::expected<std::size_t, frame_error> decode_current(std::byte* out,
                                                          std::size_t capacity) const {
        auto const& block = walker_.block();
        return decode_frame_block(walker_.frame(), block.header, block.data, block.stored, out,
                                  capacity, history_);
    }

    // A block of `size` raw bytes past the frame's content size or past `max_size`.
    std::optional<frame_error> size_failure(std::size_t size) const noexcept {
        auto const& frame = walker_.frame();
        if (frame.content_size && size > *frame.content_size - frame_raw_) {
            return frame_error{read_errc::size_mismatch, walker_.block().header};
        }
        if (max_size_ != 0 && size > max_size_ - raw_) {
            return frame_error{read_errc::size_limit, max_size_};
        }
        return std::nullopt;
    }

    std::optional<std::size_t> fail_overflow(std::size_t size) {
        auto const failure = size_failure(size).value_or(
            frame_error{read_errc::bad_block, walker_.block().header});
        return fail_decode(failure.code, failure.offset);
    }

    bool fail(read_errc code, std::size_t offset) {
        error_ = frame_error{code, offset};
        return false;
    }

    std::optional<std::size_t> fail_decode(read_errc code, std::size_t offset) {
        fail(code, offset);
        return std::nullopt;
    }

    // Linked blocks: the last 64 KiB of the frame's raw bytes are the next block's dictionary.
    void remember(std::span<std::byte const> raw) {
        if (raw.size() >= history_size) {
            history_.assign(raw.end() - history_size, raw.end());
            return;
        }
        auto const total = history_.size() + raw.size();
        if (total > history_size) {
            history_.erase(history_.begin(),
                           history_.begin() + static_cast<std::ptrdiff_t>(total - history_size));
        }
        history_.insert(history_.end(), raw.begin(), raw.end());
    }

    frame_walker walker_;
    std::size_t max_size_;
    std::size_t raw_ = 0;
    std::uint64_t frame_raw_ = 0;
    xxh32_state checksum_;
    std::vector<std::byte> history_;
    std::optional<frame_error> error_;
};

} // namespace bq::format::bqz::detail
