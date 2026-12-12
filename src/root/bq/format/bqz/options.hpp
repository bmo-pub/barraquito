#pragma once

#include <bq/format/bqd/options.hpp>
#include <bq/format/detail/limits.hpp>

#include <cstddef>
#include <cstdint>
#include <limits>

namespace bq::format::bqz {

inline constexpr std::size_t default_max_size =
    std::numeric_limits<std::size_t>::digits > 32
        ? static_cast<std::size_t>(std::uint64_t{1} << 32)
        : std::numeric_limits<std::size_t>::max();

struct read_options {
    std::size_t max_depth = bq::format::detail::bqd_tier.max_depth;
    std::size_t max_entries = bq::format::detail::bqd_tier.max_entries;
    std::size_t max_size = default_max_size; // raw bytes; 0 = no limit
    std::size_t threads = 1;                 // 0 = max_concurrency()
};

struct write_options {
    std::size_t max_alignment = 64;
    std::size_t max_run = 16;
    std::size_t acceleration = 1;     // 1 = LZ4 level 1; N = `lz4 --fast N`
    std::size_t block_size = 1048576; // 65536, 262144, 1048576 or 4194304
    std::size_t threads = 1;          // 0 = max_concurrency()
    bool content_checksum = false;
};

static_assert(read_options{}.max_depth == bqd::read_options{}.max_depth);
static_assert(read_options{}.max_entries == bqd::read_options{}.max_entries);
static_assert(write_options{}.max_alignment == bqd::write_options{}.max_alignment);
static_assert(write_options{}.max_run == bqd::write_options{}.max_run);

} // namespace bq::format::bqz
