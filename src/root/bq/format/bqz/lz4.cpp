#include <bq/format/bqz/detail/lz4.hpp>

#include <climits>
#include <cstddef>

// ADR 0066: every lz4 and xxHash symbol gets internal linkage, so a program may link its own lz4
// too. The four declarations below are lz4 functions that the visibility macros do not reach.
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

static_assert(LZ4_VERSION_NUMBER == 11101, "bqz is built and tested with lz4 1.11.1");

namespace bq::format::bqz::detail {

static_assert(sizeof(LZ4_stream_t) == lz4_stream_size);
static_assert(alignof(LZ4_stream_t) == lz4_stream_alignment);
static_assert(sizeof(XXH32_state_t) == xxh32_state_size);
static_assert(alignof(XXH32_state_t) == xxh32_state_alignment);

namespace {

bool fits_int(std::size_t size) {
    return size <= static_cast<std::size_t>(INT_MAX);
}

int clamp_to_int(std::size_t size) {
    return fits_int(size) ? static_cast<int>(size) : INT_MAX;
}

char const* chars(std::byte const* bytes) {
    return reinterpret_cast<char const*>(bytes);
}

std::ptrdiff_t decoded_size(int result) {
    return result < 0 ? -1 : result;
}

}  // namespace

std::ptrdiff_t decode_block(std::span<std::byte const> data, std::byte* out, std::size_t capacity) {
    if (!fits_int(data.size())) {
        return -1;
    }
    return decoded_size(LZ4_decompress_safe(chars(data.data()), reinterpret_cast<char*>(out),
                                            static_cast<int>(data.size()), clamp_to_int(capacity)));
}

std::ptrdiff_t decode_block_linked(std::span<std::byte const> data, std::byte* out,
                                   std::size_t capacity, std::span<std::byte const> dictionary) {
    if (!fits_int(data.size()) || !fits_int(dictionary.size())) {
        return -1;
    }
    return decoded_size(LZ4_decompress_safe_usingDict(
        chars(data.data()), reinterpret_cast<char*>(out), static_cast<int>(data.size()),
        clamp_to_int(capacity), chars(dictionary.data()), static_cast<int>(dictionary.size())));
}

std::size_t compress_bound(std::size_t raw_size) {
    return fits_int(raw_size) ? static_cast<std::size_t>(LZ4_compressBound(static_cast<int>(raw_size)))
                              : 0;
}

compressor::compressor() noexcept {
    LZ4_initStream(stream_, sizeof stream_);
}

std::size_t compressor::compress(std::span<std::byte const> raw, std::byte* out,
                                 std::size_t capacity, int acceleration) noexcept {
    if (!fits_int(raw.size())) {
        return 0;
    }
    int const size = LZ4_compress_fast_extState_fastReset(
        stream_, chars(raw.data()), reinterpret_cast<char*>(out), static_cast<int>(raw.size()),
        clamp_to_int(capacity), acceleration);
    return size > 0 ? static_cast<std::size_t>(size) : 0;
}

std::uint32_t xxh32(std::span<std::byte const> bytes) noexcept {
    return XXH32(bytes.data(), bytes.size(), 0);
}

xxh32_state::xxh32_state() noexcept {
    XXH32_reset(reinterpret_cast<XXH32_state_t*>(state_), 0);
}

void xxh32_state::update(std::span<std::byte const> bytes) noexcept {
    XXH32_update(reinterpret_cast<XXH32_state_t*>(state_), bytes.data(), bytes.size());
}

std::uint32_t xxh32_state::digest() const noexcept {
    return XXH32_digest(reinterpret_cast<XXH32_state_t const*>(state_));
}

}  // namespace bq::format::bqz::detail
