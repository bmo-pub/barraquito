#pragma once

#include <cstddef>

namespace bq::format::ue_ini {

struct read_options {
    std::size_t max_entries = 0;
};

// ADR 0021: the layout is fixed.
struct write_options {};

} // namespace bq::format::ue_ini
