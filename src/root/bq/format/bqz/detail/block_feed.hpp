#pragma once

#include <bq/format/bqz/detail/frame_reader.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

namespace bq::format::bqz::detail {

// The parser's window over the raw stream, shared by the serial and the parallel block feed.
// Blocks arrive in areas with a gap in front; a token tail of at most `gap` bytes moves into the
// gap in front of the next block, a longer one goes through the spill vector.
class raw_window {
public:
    static constexpr std::size_t gap = 64 * 1024;

    explicit raw_window(std::uint8_t const* base) noexcept : base_(base) {}

    std::size_t offset(std::uint8_t const* at) const noexcept {
        return base_offset_ + static_cast<std::size_t>(at - base_);
    }

    bool spilled() const noexcept { return spilled_; }

    // The window moves: the byte at raw offset `at_offset` is now at `to`.
    void rebase(std::size_t at_offset, std::uint8_t const* to) noexcept {
        base_offset_ = at_offset;
        base_ = to;
    }

    // Before the next block arrives in `area`: the tail `[at, end)` moves in front of `area`
    // (true) or into the spill vector (false).
    bool keep_tail(std::uint8_t const*& at, std::uint8_t const* end, std::uint8_t* area) {
        auto const have = static_cast<std::size_t>(end - at);
        tail_offset_ = offset(at);
        if (have <= gap) {
            auto* const to = area - have;
            if (have != 0) {
                std::memmove(to, at, have);
            }
            rebase(tail_offset_, to);
            spilled_ = false;
            at = to;
            return true;
        }
        if (spilled_) {
            spill_.erase(spill_.begin(), spill_.begin() + (at - spill_.data()));
        } else {
            spill_.assign(at, end);
        }
        return false;
    }

    // After `keep_tail`: the window ends after the `size` bytes of the block in `area`.
    void join(std::uint8_t const*& at, std::uint8_t const*& end, bool kept,
              std::uint8_t const* area, std::size_t size) {
        if (kept) {
            end = area + size;
            return;
        }
        spill_.insert(spill_.end(), area, area + size);
        rebase(tail_offset_, spill_.data());
        spilled_ = true;
        at = spill_.data();
        end = at + spill_.size();
    }

    // A long Payload: copies the window's bytes to `to` and empties the window. Returns the
    // number of bytes copied.
    std::size_t take_all(std::byte* to, std::uint8_t const*& at, std::uint8_t const* end) noexcept {
        auto const have = static_cast<std::size_t>(end - at);
        if (have != 0) {
            std::memcpy(to, at, have);
        }
        at = end;
        return have;
    }

    // A long Payload took the first `taken` bytes of the block at raw offset `start`, in `area`.
    void resume(std::uint8_t const*& at, std::uint8_t const*& end, std::uint8_t const* area,
                std::size_t start, std::size_t taken, std::size_t size) noexcept {
        rebase(start, area);
        spilled_ = false;
        at = area + taken;
        end = area + size;
    }

private:
    std::vector<std::uint8_t> spill_;
    std::uint8_t const* base_;
    std::size_t base_offset_ = 0;
    std::size_t tail_offset_ = 0;
    bool spilled_ = false;
};

// Spec "Parser input policy", block feed: bqd's parser reads the raw stream block by block, in
// a slot `[gap | block area]`. Small blocks are appended after the window while the slot has
// room.
class block_feed {
public:
    static constexpr std::size_t gap = raw_window::gap;

    // `total`: the raw size of the stream, when every data frame has a content size.
    block_feed(frame_reader& reader, std::optional<std::uint64_t> total, std::size_t max_size,
               std::size_t block_maximum)
        : reader_(reader), max_size_(max_size), capacity_(gap + block_maximum),
          slot_(new std::byte[capacity_]), window_(block_area()) {
        if (total) {
            total_ = static_cast<std::size_t>(
                std::min<std::uint64_t>(*total, std::numeric_limits<std::size_t>::max()));
        }
    }

    std::uint8_t const* first() const noexcept { return block_area(); }
    std::uint8_t const* last() const noexcept { return block_area(); }

    bool refill(std::uint8_t const*& at, std::uint8_t const*& end, std::size_t need) {
        while (static_cast<std::size_t>(end - at) < need) {
            if (!reader_.next()) {
                ended_ = !reader_.error();
                return false;
            }
            auto const bound = reader_.bound();
            if (!window_.spilled() && slot_room(end) >= bound) {
                auto const size = decode(const_cast<std::uint8_t*>(end), bound);
                if (!size) {
                    return false;
                }
                end += *size;
                continue;
            }
            bool const kept = window_.keep_tail(at, end, block_area());
            auto const size = decode(block_area(), capacity_ - gap);
            if (!size) {
                return false;
            }
            window_.join(at, end, kept, block_area(), *size);
        }
        return true;
    }

    std::size_t remaining(std::uint8_t const* at, std::uint8_t const* end) const noexcept {
        auto const consumed = offset(at);
        if (total_) {
            return *total_ - consumed;
        }
        if (ended_) {
            return static_cast<std::size_t>(end - at);
        }
        return (max_size_ != 0 ? max_size_ : std::numeric_limits<std::size_t>::max()) - consumed;
    }

    std::size_t offset(std::uint8_t const* at) const noexcept { return window_.offset(at); }

    // A long Payload: the window's bytes, then block by block. A block that fits in the rest of
    // the Payload decodes straight into it.
    bool payload_fill(std::byte* to, std::size_t length, std::uint8_t const*& at,
                      std::uint8_t const*& end) {
        auto const have = window_.take_all(to, at, end);
        to += have;
        auto rest = length - have;
        while (rest != 0) {
            if (!reader_.next()) {
                ended_ = !reader_.error();
                return false;
            }
            auto const bound = reader_.bound();
            if (bound <= rest) {
                auto const size = reader_.decode(to, bound);
                if (!size) {
                    return false;
                }
                to += *size;
                rest -= *size;
                window_.rebase(reader_.raw_size(), end);
                continue;
            }
            auto const start = reader_.raw_size();
            auto const size = decode(block_area(), capacity_ - gap);
            if (!size) {
                return false;
            }
            auto const taken = std::min(*size, rest);
            if (taken != 0) {
                std::memcpy(to, block_area(), taken);
            }
            to += taken;
            rest -= taken;
            window_.resume(at, end, block_area(), start, taken, *size);
        }
        return true;
    }

    // True once the reader passed the end of the input without an error.
    bool ended() const noexcept { return ended_; }

    // Decodes the rest of the stream; false on a frame error.
    bool drain() {
        while (reader_.next()) {
            if (!decode(block_area(), capacity_ - gap)) {
                return false;
            }
        }
        ended_ = !reader_.error();
        return ended_;
    }

private:
    std::uint8_t* block_area() const noexcept {
        return reinterpret_cast<std::uint8_t*>(slot_.get()) + gap;
    }

    std::size_t slot_room(std::uint8_t const* end) const noexcept {
        auto const* const slot_end = reinterpret_cast<std::uint8_t const*>(slot_.get()) + capacity_;
        return static_cast<std::size_t>(slot_end - end);
    }

    std::optional<std::size_t> decode(std::uint8_t* out, std::size_t capacity) {
        return reader_.decode(reinterpret_cast<std::byte*>(out), capacity);
    }

    frame_reader& reader_;
    std::optional<std::size_t> total_;
    std::size_t max_size_;
    std::size_t capacity_;
    std::unique_ptr<std::byte[]> slot_;
    raw_window window_;
    bool ended_ = false;
};

} // namespace bq::format::bqz::detail
