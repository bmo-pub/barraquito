#include "lz4_frames.hpp"

// A private copy with internal linkage, as the library does in format/bqz/lz4.cpp: the four
// declarations are lz4 functions that the visibility macros do not reach.
#define LZ4LIB_VISIBILITY static
#define LZ4_PUBLISH_STATIC_FUNCTIONS
#define LZ4_STATIC_LINKING_ONLY
#define XXH_INLINE_ALL
#include <stddef.h>
extern "C" {
union LZ4_stream_u;
static int LZ4_compress_destSize_extState(void*, const char*, char*, int*, int, int);
static int LZ4_compress_forceExtDict(LZ4_stream_u*, const char*, char*, int);
static int LZ4_decompress_safe_forceExtDict(const char*, char*, int, int, const void*, size_t);
static int LZ4_decompress_safe_partial_forceExtDict(const char*, char*, int, int, int, const void*,
                                                    size_t);
}
#include <lz4.c>
#include <xxhash.h>

#include <algorithm>
#include <cstdint>
#include <optional>

namespace bq::benchmark {

namespace {

constexpr std::uint32_t frame_magic = 0x184D2204;
constexpr std::size_t block_size = std::size_t{1} << 20;
constexpr std::size_t history_size = 64 * 1024;
constexpr std::uint32_t uncompressed_block = 0x80000000;

// FLG: version 01, independent blocks, content size present. BD: 1 MiB blocks.
constexpr std::byte written_flags{0x68};
constexpr std::byte written_block_descriptor{0x60};

enum flags : unsigned {
    independent_blocks = 0x20,
    block_checksums = 0x10,
    content_size = 0x08,
    content_checksum = 0x04,
    dictionary_id = 0x01,
};

void put_le(bytes& out, std::uint64_t value, int count) {
    for (int i = 0; i < count; ++i) {
        out.push_back(static_cast<std::byte>(value >> (8 * i)));
    }
}

std::optional<std::uint64_t> get_le(std::span<std::byte const> data, std::size_t& at, int count) {
    if (data.size() - at < static_cast<std::size_t>(count)) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (int i = 0; i < count; ++i) {
        value |= std::to_integer<std::uint64_t>(data[at + i]) << (8 * i);
    }
    at += count;
    return value;
}

char const* chars(std::byte const* data) {
    return reinterpret_cast<char const*>(data);
}

template <class Out>
bool decompress(std::span<std::byte const> frame, Out& out) {
    std::size_t at = 0;
    if (get_le(frame, at, 4) != frame_magic || frame.size() - at < 3) {
        return false;
    }
    auto const flag_bits = std::to_integer<unsigned>(frame[at]);
    auto const size_id = (std::to_integer<unsigned>(frame[at + 1]) >> 4) & 7;
    at += 2;
    if ((flag_bits >> 6) != 1 || (flag_bits & dictionary_id) || size_id < 4) {
        return false;
    }
    auto const max_block = std::size_t{1} << (8 + 2 * size_id);
    std::optional<std::uint64_t> expected;
    if (flag_bits & content_size) {
        expected = get_le(frame, at, 8);
        if (!expected) {
            return false;
        }
    }
    ++at;
    out.clear();
    if (expected) {
        out.resize(static_cast<std::size_t>(*expected));
    }
    std::size_t length = 0;
    while (true) {
        auto const header = get_le(frame, at, 4);
        if (!header) {
            return false;
        }
        if (*header == 0) {
            break;
        }
        auto const size = static_cast<std::size_t>(*header & ~std::uint64_t{uncompressed_block});
        if (frame.size() - at < size) {
            return false;
        }
        if (!expected && out.size() < length + max_block) {
            out.resize(length + max_block);
        }
        auto* const target = reinterpret_cast<char*>(out.data()) + length;
        auto const room = static_cast<int>(std::min(max_block, out.size() - length));
        int decoded;
        if (*header & uncompressed_block) {
            if (size > static_cast<std::size_t>(room)) {
                return false;
            }
            std::copy_n(chars(frame.data() + at), size, target);
            decoded = static_cast<int>(size);
        } else if (flag_bits & independent_blocks) {
            decoded = LZ4_decompress_safe(chars(frame.data() + at), target,
                                          static_cast<int>(size), room);
        } else {
            auto const history = std::min(length, history_size);
            decoded = LZ4_decompress_safe_usingDict(chars(frame.data() + at), target,
                                                    static_cast<int>(size), room,
                                                    target - history, static_cast<int>(history));
        }
        if (decoded < 0) {
            return false;
        }
        length += static_cast<std::size_t>(decoded);
        at += size + ((flag_bits & block_checksums) ? 4 : 0);
    }
    if (expected && length != *expected) {
        return false;
    }
    out.resize(length);
    return true;
}

} // namespace

bytes lz4_compress(std::span<std::byte const> raw) {
    bytes out;
    put_le(out, frame_magic, 4);
    out.push_back(written_flags);
    out.push_back(written_block_descriptor);
    put_le(out, raw.size(), 8);
    auto const descriptor = std::span(out).subspan(4);
    out.push_back(static_cast<std::byte>(XXH32(descriptor.data(), descriptor.size(), 0) >> 8));
    for (std::size_t offset = 0; offset < raw.size(); offset += block_size) {
        auto const size = std::min(block_size, raw.size() - offset);
        auto const header_at = out.size();
        put_le(out, 0, 4);
        auto const bound = static_cast<std::size_t>(LZ4_compressBound(static_cast<int>(size)));
        out.resize(header_at + 4 + bound);
        auto const written = LZ4_compress_default(
            chars(raw.data() + offset), reinterpret_cast<char*>(out.data() + header_at + 4),
            static_cast<int>(size), static_cast<int>(bound));
        std::uint32_t header;
        if (written <= 0 || static_cast<std::size_t>(written) >= size) {
            std::copy_n(raw.data() + offset, size, out.data() + header_at + 4);
            out.resize(header_at + 4 + size);
            header = static_cast<std::uint32_t>(size) | uncompressed_block;
        } else {
            out.resize(header_at + 4 + static_cast<std::size_t>(written));
            header = static_cast<std::uint32_t>(written);
        }
        for (int i = 0; i < 4; ++i) {
            out[header_at + i] = static_cast<std::byte>(header >> (8 * i));
        }
    }
    put_le(out, 0, 4);
    return out;
}

bool lz4_decompress(std::span<std::byte const> frame, std::string& out) {
    return decompress(frame, out);
}

bool lz4_decompress(std::span<std::byte const> frame, bytes& out) {
    return decompress(frame, out);
}

} // namespace bq::benchmark
