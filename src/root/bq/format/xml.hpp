#pragma once

#include <bq/format/frontend.hpp>
#include <bq/format/xml/backend.hpp>

namespace bq {

inline constexpr format::frontend<format::xml::backend> xml{};

} // namespace bq
