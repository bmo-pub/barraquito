#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::bqd {

struct read_options {
    std::size_t max_depth = bq::format::detail::bqd_tier.max_depth;
    std::size_t max_entries = bq::format::detail::bqd_tier.max_entries;
};

struct write_options {
    std::size_t max_alignment = 64;
    std::size_t max_run = 16;
};

} // namespace bq::format::bqd
