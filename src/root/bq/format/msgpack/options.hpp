#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::msgpack {

struct read_options {
    std::size_t max_depth = bq::format::detail::binary_data_tier.max_depth;
    std::size_t max_entries = bq::format::detail::binary_data_tier.max_entries;
};

struct write_options {};

} // namespace bq::format::msgpack
