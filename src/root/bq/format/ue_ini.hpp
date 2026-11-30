#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/ue_ini/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::ue_ini::backend> ue_ini{};

} // namespace bq
