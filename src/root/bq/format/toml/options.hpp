#pragma once

#include <bq/format/detail/limits.hpp>

#include <cstddef>

namespace bq::format::toml {

struct read_options {
    std::size_t max_depth = bq::format::detail::configuration_tier.max_depth;
    std::size_t max_entries = bq::format::detail::configuration_tier.max_entries;
};

// No options: the layout is fixed.
struct write_options {};

} // namespace bq::format::toml
