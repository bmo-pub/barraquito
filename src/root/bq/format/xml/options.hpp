#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/line_ending.hpp>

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
    std::size_t text_limit = bq::format::detail::text_format_text_limit;
    std::size_t base64_line_width = 76;
    bool declaration = false;
    bool ascii = false;
    format::line_ending line_ending = format::line_ending::lf;
    bool final_newline = false;
};

} // namespace bq::format::xml
