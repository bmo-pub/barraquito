#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::xml {

enum class whitespace { keep, drop };

enum class comments { keep, drop };

struct read_options {
    std::size_t max_depth = bq::format::detail::text_data_tier.max_depth;
    std::size_t max_entries = bq::format::detail::text_data_tier.max_entries;
    xml::whitespace whitespace = whitespace::keep;
    xml::comments comments = comments::keep;
};

struct write_options {
    std::size_t indent = 0;
};

} // namespace bq::format::xml
