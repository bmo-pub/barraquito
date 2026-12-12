#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::toml {

struct read_options {
    std::size_t max_depth = bq::format::detail::configuration_tier.max_depth;
    std::size_t max_entries = bq::format::detail::configuration_tier.max_entries;
};

struct write_options {
    std::size_t line_width = 120;
    std::size_t base64_line_width = 76;
    std::size_t text_limit = bq::format::detail::text_format_text_limit;
    std::size_t indent = 2;
    bool multiline_arrays = false;
    bool literal_strings = false;
    bool dotted_tables = false;
    bool ascii = false;
    bool compact = false;
};

} // namespace bq::format::toml
