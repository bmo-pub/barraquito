#pragma once

#include <string_view>

// ADR 0014.
namespace bq::format::json::detail::names {

inline constexpr std::string_view number = "num";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view null = "null";
inline constexpr std::string_view string = "str";

} // namespace bq::format::json::detail::names
