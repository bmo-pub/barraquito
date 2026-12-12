#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::ubjson {

struct read_options {
    std::size_t max_depth = bq::format::detail::binary_data_tier.max_depth;
    std::size_t max_entries = bq::format::detail::binary_data_tier.max_entries;
};

enum class optimization { count, none };

struct write_options {
    ubjson::optimization optimization = optimization::count;
    std::size_t text_limit = bq::format::detail::binary_format_text_limit;
};

} // namespace bq::format::ubjson
