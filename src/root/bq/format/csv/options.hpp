#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/line_ending.hpp>

#include <cstddef>

namespace bq::format::csv {

struct read_options {
    bool header = true;
    char separator = ',';
    char quote = '"';
    std::size_t max_entries = bq::format::detail::text_data_tier.max_entries;
};

using line_ending = format::line_ending;

enum class quoting { minimal, all };

struct write_options {
    bool header = true;
    char separator = ',';
    char quote = '"';
    csv::line_ending line_ending = line_ending::crlf;
    csv::quoting quoting = quoting::minimal;
    bool bom = false;
};

} // namespace bq::format::csv
