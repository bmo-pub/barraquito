#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/line_ending.hpp>

#include <cstddef>

namespace bq::format::yaml {

struct read_options {
    std::size_t max_depth = bq::format::detail::text_data_tier.max_depth;
    std::size_t max_entries = bq::format::detail::text_data_tier.max_entries;
    bool dereference = false;
};

struct write_options {
    std::size_t indent = 2;
    bool indentless_sequences = false;
    std::size_t line_width = 120;
    std::size_t max_plain_size = 128;
    std::size_t base64_line_width = 76;
    std::size_t text_limit = bq::format::detail::text_format_text_limit;
    bool plain_yaml11_words = false;
    bool ascii = false;
    format::line_ending line_ending = format::line_ending::lf;
    std::size_t flow_width = 0;
};

} // namespace bq::format::yaml
