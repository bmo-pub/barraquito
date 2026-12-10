#pragma once

#include <bq/detail/config.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

// The lz4 and xxHash functions bqz needs. Only lz4.cpp includes lz4 (a private copy with
// internal linkage), so no header leaks lz4.h or xxhash.h.
namespace bq::format::bqz::detail {

// LZ4_decompress_safe. Returns the decoded size, or -1.
BQ_PUBLIC_API std::ptrdiff_t decode_block(std::span<std::byte const> data, std::byte* out,
                                          std::size_t capacity);

// LZ4_decompress_safe_usingDict; `dictionary` is the raw output just before `out` (up to 64 KiB).
// Returns the decoded size, or -1.
BQ_PUBLIC_API std::ptrdiff_t decode_block_linked(std::span<std::byte const> data, std::byte* out,
                                                 std::size_t capacity,
                                                 std::span<std::byte const> dictionary);

// LZ4_compressBound.
BQ_PUBLIC_API std::size_t compress_bound(std::size_t raw_size);

// sizeof and alignof of LZ4_stream_t (LZ4_MEMORY_USAGE 14) and XXH32_state_t; lz4.cpp checks them.
inline constexpr std::size_t lz4_stream_size = (std::size_t{1} << 14) + 32;
inline constexpr std::size_t lz4_stream_alignment = alignof(void*);
inline constexpr std::size_t xxh32_state_size = 48;
inline constexpr std::size_t xxh32_state_alignment = 4;

// One per compressing thread.
class BQ_PUBLIC_API compressor {
public:
    compressor() noexcept;
    compressor(compressor const&) = delete;
    compressor& operator=(compressor const&) = delete;

    // LZ4_compress_fast_extState_fastReset. Returns the compressed size, or 0.
    std::size_t compress(std::span<std::byte const> raw, std::byte* out, std::size_t capacity,
                         int acceleration) noexcept;

private:
    alignas(lz4_stream_alignment) std::byte stream_[lz4_stream_size];
};

// XXH32 with seed 0.
BQ_PUBLIC_API std::uint32_t xxh32(std::span<std::byte const> bytes) noexcept;

class BQ_PUBLIC_API xxh32_state {
public:
    xxh32_state() noexcept;

    void update(std::span<std::byte const> bytes) noexcept;
    std::uint32_t digest() const noexcept;

private:
    alignas(xxh32_state_alignment) std::byte state_[xxh32_state_size];
};

}  // namespace bq::format::bqz::detail
