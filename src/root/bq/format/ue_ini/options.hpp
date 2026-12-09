#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::ue_ini {

struct read_options {
    std::size_t max_entries = bq::format::detail::configuration_tier.max_entries;
};

// No options: the layout is fixed.
struct write_options {};

} // namespace bq::format::ue_ini
