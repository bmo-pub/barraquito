#pragma once

#include <cstddef>

namespace bq::format::ubjson {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

enum class optimization { count, none };

struct write_options {
    ubjson::optimization optimization = optimization::count;
};

} // namespace bq::format::ubjson
