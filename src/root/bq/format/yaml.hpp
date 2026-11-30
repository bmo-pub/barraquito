#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/yaml/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::yaml::backend> yaml{};

} // namespace bq
