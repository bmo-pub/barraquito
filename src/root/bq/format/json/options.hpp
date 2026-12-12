#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/line_ending.hpp>

#include <cstddef>

namespace bq::format::json {

struct read_options {
    std::size_t max_depth = bq::format::detail::text_data_tier.max_depth;
    std::size_t max_entries = bq::format::detail::text_data_tier.max_entries;
};

struct write_options {
    std::size_t indent = 0;
    std::size_t text_limit = bq::format::detail::text_format_text_limit;
    bool ascii = false;
    bool final_newline = false;
    format::line_ending line_ending = format::line_ending::lf;
    std::size_t flow_width = 0;
};

} // namespace bq::format::json
