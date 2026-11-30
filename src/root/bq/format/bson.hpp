#pragma once

#include <bq/format/bson/backend.hpp>
#include <bq/format/frontend.hpp>

namespace bq {

inline constexpr format::frontend<format::bson::backend> bson{};

} // namespace bq
