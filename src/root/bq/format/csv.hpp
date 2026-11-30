#pragma once

#include <bq/format/csv/backend.hpp>
#include <bq/format/frontend.hpp>

namespace bq {

inline constexpr format::frontend<format::csv::backend> csv{};

} // namespace bq
