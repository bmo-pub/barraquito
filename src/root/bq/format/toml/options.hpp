#pragma once

#include <cstddef>

namespace bq::format::toml {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

// ADR 0021: the layout is fixed.
struct write_options {};

} // namespace bq::format::toml
