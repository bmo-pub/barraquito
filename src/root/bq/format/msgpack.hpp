#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/msgpack/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::msgpack::backend> msgpack{};

} // namespace bq
