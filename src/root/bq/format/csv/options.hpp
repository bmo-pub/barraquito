#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::csv {

struct read_options {
    bool header = true;
    char separator = ',';
    std::size_t max_entries = bq::format::detail::text_data_tier.max_entries;
};

enum class line_ending { crlf, lf };

enum class quoting { minimal, all };

struct write_options {
    bool header = true;
    char separator = ',';
    csv::line_ending line_ending = line_ending::crlf;
    csv::quoting quoting = quoting::minimal;
};

} // namespace bq::format::csv
