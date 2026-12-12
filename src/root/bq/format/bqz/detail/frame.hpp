#pragma once

#include <bq/format/bqz/detail/lz4.hpp>
#include <bq/format/bqz/error.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <optional>
#include <span>
#include <vector>

// The LZ4 Frame format (lz4's doc/lz4_Frame_format.md).
namespace bq::format::bqz::detail {

inline constexpr std::uint32_t frame_magic = 0x184D2204u;

// Version 01, independent blocks, content size present.
inline constexpr std::uint8_t written_flg = 0x68;
inline constexpr std::uint8_t content_checksum_flag = 0x04;

inline constexpr std::size_t max_acceleration = 65537;

// The BD byte of a block maximum: 64 KiB, 256 KiB, 1 MiB or 4 MiB.
constexpr std::optional<std::uint8_t> block_descriptor(std::size_t block_maximum) noexcept {
    for (std::uint8_t code = 4; code <= 7; ++code) {
        if (block_maximum == std::size_t{1} << (8 + 2 * code)) {
            return static_cast<std::uint8_t>(code << 4);
        }
    }
    return std::nullopt;
}

inline constexpr std::size_t written_header_size = 15;

// Magic, FLG, BD, content size and header checksum of a frame that bqz writes.
inline std::array<std::byte, written_header_size> frame_header(std::uint8_t bd,
                                                               std::uint64_t content_size,
                                                               bool content_checksum) {
    std::array<std::byte, written_header_size> header{};
    auto const put = [&](std::size_t at, std::uint64_t value, std::size_t size) {
        for (std::size_t i = 0; i < size; ++i) {
            header[at + i] = static_cast<std::byte>(value >> (8 * i));
        }
    };
    put(0, frame_magic, 4);
    put(4, written_flg | (content_checksum ? content_checksum_flag : 0), 1);
    put(5, bd, 1);
    put(6, content_size, 8);
    auto const checksum = xxh32(std::span(header).subspan(4, 10));
    put(14, (checksum >> 8) & 0xFF, 1);
    return header;
}

inline constexpr std::uint32_t legacy_magic = 0x184C2102u;
inline constexpr std::uint32_t skippable_magic = 0x184D2A50u;
inline constexpr std::uint32_t skippable_mask = 0xFFFFFFF0u;

inline std::uint32_t load_u32(std::byte const* at) noexcept {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        value |= std::uint32_t{std::to_integer<std::uint8_t>(at[i])} << (8 * i);
    }
    return value;
}

inline std::uint64_t load_u64(std::byte const* at) noexcept {
    return load_u32(at) | std::uint64_t{load_u32(at + 4)} << 32;
}

struct frame_error {
    read_errc code;
    std::size_t offset;
};

struct frame_info {
    std::size_t start = 0;
    std::uint8_t flg = 0;
    std::size_t block_maximum = 0;
    std::optional<std::uint64_t> content_size;

    bool linked() const noexcept { return (flg & 0x20) == 0; }
    bool block_checksums() const noexcept { return (flg & 0x10) != 0; }
    bool content_checksum() const noexcept { return (flg & 0x04) != 0; }
};

struct block_info {
    std::size_t header = 0;
    std::span<std::byte const> data;
    bool stored = false;
    std::size_t checksum = 0;
};

// The raw bytes of a block of `frame` in `out`: the block checksum first, when the frame has
// them, then a copy of a stored block or the decode of a compressed one. `bad_block` also when
// the bytes do not fit in `capacity`.
inline std::expected<std::size_t, frame_error>
decode_frame_block(frame_info const& frame, std::size_t header, std::span<std::byte const> data,
                   bool stored, std::byte* out, std::size_t capacity,
                   std::span<std::byte const> history = {}) {
    auto const checksum = header + 4 + data.size();
    if (frame.block_checksums() && xxh32(data) != load_u32(data.data() + data.size())) {
        return std::unexpected(frame_error{read_errc::checksum_mismatch, checksum});
    }
    if (stored) {
        if (data.size() > capacity) {
            return std::unexpected(frame_error{read_errc::bad_block, header});
        }
        if (!data.empty()) {
            std::memcpy(out, data.data(), data.size());
        }
        return data.size();
    }
    auto const decoded = frame.linked() ? decode_block_linked(data, out, capacity, history)
                                        : decode_block(data, out, capacity);
    if (decoded < 0) {
        return std::unexpected(frame_error{read_errc::bad_block, header});
    }
    return static_cast<std::size_t>(decoded);
}

// Walks the frame structure without decoding. Checksums of blocks and content are located, not
// verified.
class frame_walker {
public:
    enum class event { frame, block, frame_end, end, error };

    explicit frame_walker(std::span<std::byte const> input) noexcept : input_(input) {}

    event next() noexcept {
        if (failed_) {
            return event::error;
        }
        if (in_frame_) {
            return read_block();
        }
        for (;;) {
            auto const left = input_.size() - at_;
            if (left == 0) {
                return at_ == 0 ? fail(read_errc::truncated_frame, 0) : event::end;
            }
            if (left < 4) {
                return fail(read_errc::truncated_frame, at_);
            }
            auto const magic = load_u32(input_.data() + at_);
            if (magic == frame_magic) {
                return read_header();
            }
            if ((magic & skippable_mask) != skippable_magic) {
                return fail(magic == legacy_magic ? read_errc::unsupported_frame
                                                  : read_errc::bad_frame,
                            at_);
            }
            if (left < 8 || left - 8 < load_u32(input_.data() + at_ + 4)) {
                return fail(read_errc::truncated_frame, at_);
            }
            at_ += 8 + load_u32(input_.data() + at_ + 4);
        }
    }

    frame_info const& frame() const noexcept { return frame_; }
    block_info const& block() const noexcept { return block_; }
    frame_error const& error() const noexcept { return error_; }

    // After `frame_end`: the compressed offsets of the end mark and of the content checksum.
    std::size_t end_mark() const noexcept { return end_mark_; }
    std::size_t content_checksum() const noexcept { return end_mark_ + 4; }

    std::uint32_t load(std::size_t at) const noexcept { return load_u32(input_.data() + at); }

private:
    event fail(read_errc code, std::size_t at) noexcept {
        failed_ = true;
        error_ = {code, at};
        return event::error;
    }

    event read_header() noexcept {
        auto const start = at_;
        auto const left = input_.size() - start;
        if (left < 5) {
            return fail(read_errc::truncated_frame, start);
        }
        auto const flg = std::to_integer<std::uint8_t>(input_[start + 4]);
        if ((flg >> 6) != 1 || (flg & 0x02) != 0) {
            return fail(read_errc::bad_frame, start + 4);
        }
        if (left < 6) {
            return fail(read_errc::truncated_frame, start);
        }
        auto const bd = std::to_integer<std::uint8_t>(input_[start + 5]);
        if ((bd & 0x8F) != 0 || (bd >> 4) < 4) {
            return fail(read_errc::bad_frame, start + 5);
        }
        std::size_t const size = 7 + ((flg & 0x08) != 0 ? 8 : 0) + ((flg & 0x01) != 0 ? 4 : 0);
        if (left < size) {
            return fail(read_errc::truncated_frame, start);
        }
        auto const checksum = xxh32(input_.subspan(start + 4, size - 5));
        if (((checksum >> 8) & 0xFF) != std::to_integer<std::uint8_t>(input_[start + size - 1])) {
            return fail(read_errc::bad_frame, start + size - 1);
        }
        if ((flg & 0x01) != 0) {
            return fail(read_errc::unsupported_frame, start + 4);
        }
        frame_ = {start, flg, std::size_t{1} << (8 + 2 * (bd >> 4)), std::nullopt};
        if ((flg & 0x08) != 0) {
            frame_.content_size = load_u64(input_.data() + start + 6);
        }
        at_ = start + size;
        in_frame_ = true;
        return event::frame;
    }

    event read_block() noexcept {
        auto const header = at_;
        auto const left = input_.size() - header;
        if (left < 4) {
            return fail(read_errc::truncated_frame, header);
        }
        auto const value = load(header);
        if (value == 0) {
            end_mark_ = header;
            at_ = header + 4;
            if (frame_.content_checksum()) {
                if (input_.size() - at_ < 4) {
                    return fail(read_errc::truncated_frame, at_);
                }
                at_ += 4;
            }
            in_frame_ = false;
            return event::frame_end;
        }
        std::size_t const size = value & 0x7FFFFFFFu;
        if (size > frame_.block_maximum) {
            return fail(read_errc::bad_block, header);
        }
        if (left - 4 < size) {
            return fail(read_errc::truncated_frame, header);
        }
        block_ = {header, input_.subspan(header + 4, size), (value >> 31) != 0, header + 4 + size};
        at_ = block_.checksum;
        if (frame_.block_checksums()) {
            if (input_.size() - at_ < 4) {
                return fail(read_errc::truncated_frame, at_);
            }
            at_ += 4;
        }
        return event::block;
    }

    std::span<std::byte const> input_;
    std::size_t at_ = 0;
    bool in_frame_ = false;
    bool failed_ = false;
    frame_info frame_;
    block_info block_;
    std::size_t end_mark_ = 0;
    frame_error error_{};
};

struct indexed_frame {
    frame_info info;
    // Known when every earlier data frame has a content size.
    std::optional<std::uint64_t> raw_start;
    bool parallel = false;
    std::size_t end_mark = 0;
};

struct indexed_block {
    std::span<std::byte const> data;
    std::size_t header = 0;
    bool stored = false;
    std::size_t frame = 0;
    // Right only when the frame is parallel-eligible and every earlier block of it is full.
    std::uint64_t raw_start = 0;
};

// One walk over the input, block headers only. `frames` and `blocks` are filled only for a parallel
// index.
struct frame_index {
    std::size_t data_frames = 0;
    std::size_t block_count = 0;
    std::size_t largest_block_maximum = 0;
    std::optional<std::uint64_t> total;
    bool parallel = true;
    // The first structural error: recorded here, reported by the reader that reaches it.
    std::optional<frame_error> error;
    std::optional<frame_error> size_error;
    std::vector<indexed_frame> frames;
    std::vector<indexed_block> blocks;
};

inline frame_index index_frames(std::span<std::byte const> input, std::size_t max_size,
                                bool parallel) {
    frame_index index;
    frame_walker walker(input);
    std::optional<std::uint64_t> raw_start = 0;
    std::uint64_t frame_blocks = 0;
    for (;;) {
        switch (walker.next()) {
        case frame_walker::event::frame: {
            auto const& frame = walker.frame();
            ++index.data_frames;
            frame_blocks = 0;
            index.largest_block_maximum =
                std::max(index.largest_block_maximum, frame.block_maximum);
            bool const eligible = !frame.linked() && frame.content_size.has_value();
            index.parallel = index.parallel && eligible;
            if (raw_start && frame.content_size && max_size != 0 &&
                (*raw_start > max_size || *frame.content_size > max_size - *raw_start)) {
                index.size_error = frame_error{read_errc::size_limit,
                                               static_cast<std::size_t>(*raw_start)};
                index.total.reset();
                return index;
            }
            if (parallel) {
                index.frames.push_back({frame, raw_start, eligible});
            }
            if (raw_start && frame.content_size &&
                *frame.content_size <= std::numeric_limits<std::uint64_t>::max() - *raw_start) {
                raw_start = *raw_start + *frame.content_size;
            } else {
                raw_start.reset();
            }
            break;
        }
        case frame_walker::event::block:
            ++index.block_count;
            if (parallel) {
                auto const& frame = index.frames.back();
                auto const& block = walker.block();
                index.blocks.push_back(
                    {block.data, block.header, block.stored, index.frames.size() - 1,
                     frame.raw_start.value_or(0) + frame_blocks * frame.info.block_maximum});
            }
            ++frame_blocks;
            break;
        case frame_walker::event::frame_end:
            if (parallel) {
                index.frames.back().end_mark = walker.end_mark();
            }
            break;
        case frame_walker::event::end:
            index.total = raw_start;
            return index;
        case frame_walker::event::error:
            index.error = walker.error();
            index.parallel = false;
            return index;
        }
    }
}

} // namespace bq::format::bqz::detail
