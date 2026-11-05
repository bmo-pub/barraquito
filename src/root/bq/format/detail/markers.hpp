#pragma once

#include <string_view>

namespace bq::detail::object_format::markers {

inline constexpr char prefix = '$';
inline constexpr std::string_view payload = "$";
inline constexpr std::string_view binary = "$b64";
inline constexpr std::string_view binary_key = "$b64:";
inline constexpr std::string_view key = "$key";
inline constexpr std::string_view items = "$items";
inline constexpr std::string_view pairs = "$pairs";

} // namespace bq::detail::object_format::markers
