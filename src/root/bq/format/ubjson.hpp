#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/ubjson/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::ubjson::backend> ubjson{};

} // namespace bq
