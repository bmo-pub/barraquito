#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/json/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::json::backend> json{};

} // namespace bq
