#pragma once

#include <string_view>

namespace bq::detail::object_format::markers {

inline constexpr char prefix = '$';
inline constexpr std::string_view payload = "$";
inline constexpr std::string_view binary = "$b64";
inline constexpr std::string_view envelope = "$env";
inline constexpr std::string_view envelope_key = "$key";
inline constexpr std::string_view envelope_tree = "$tree";

} // namespace bq::detail::object_format::markers
