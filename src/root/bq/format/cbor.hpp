#pragma once

#include <bq/format/cbor/backend.hpp>
#include <bq/format/frontend.hpp>

namespace bq {

inline constexpr format::frontend<format::cbor::backend> cbor{};

} // namespace bq
