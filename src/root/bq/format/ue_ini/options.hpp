#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/line_ending.hpp>

#include <cstddef>

namespace bq::format::ue_ini {

struct read_options {
    std::size_t max_entries = bq::format::detail::configuration_tier.max_entries;
};

struct write_options {
    format::line_ending line_ending = format::line_ending::lf;
};

} // namespace bq::format::ue_ini
