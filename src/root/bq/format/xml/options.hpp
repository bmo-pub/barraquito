#pragma once

#include <cstddef>

namespace bq::format::xml {

enum class whitespace { keep, drop };

enum class comments { keep, drop };

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
    xml::whitespace whitespace = whitespace::keep;
    xml::comments comments = comments::keep;
};

struct write_options {
    std::size_t indent = 0;
};

} // namespace bq::format::xml
