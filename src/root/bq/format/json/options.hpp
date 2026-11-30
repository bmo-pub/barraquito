#pragma once

#include <cstddef>

namespace bq::format::json {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

struct write_options {
    std::size_t indent = 0;
};

} // namespace bq::format::json
