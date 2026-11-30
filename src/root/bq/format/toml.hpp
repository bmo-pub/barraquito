#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/toml/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::toml::backend> toml{};

} // namespace bq
