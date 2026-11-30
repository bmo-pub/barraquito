#pragma once

#include <algorithm>
#include <array>
#include <string_view>

// ADR 0017, 0029, 0030.
namespace bq::format::yaml::detail::names {

inline constexpr std::string_view merge_key = "$bq:<<";

namespace types {
inline constexpr std::string_view string = "str";
inline constexpr std::string_view sequence = "seq";
inline constexpr std::string_view mapping = "map";
inline constexpr std::string_view null = "null";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view integer = "int";
inline constexpr std::string_view floating = "float";
inline constexpr std::string_view binary = "binary";
inline constexpr std::string_view merge = "merge";
inline constexpr std::string_view bytes = "bin";
} // namespace types

// The yaml.org type repository: `!!name` reads as the bare name; any other `tag:yaml.org,2002:`
// name reads verbatim (ADR 0030).
inline constexpr std::array<std::string_view, 15> repository = {
    types::string,  types::sequence, types::mapping, types::null, types::boolean,
    types::integer, types::floating, types::binary,  "timestamp", types::merge,
    "set",          "omap",          "pairs",        "value",     "yaml"};

constexpr bool is_repository_name(std::string_view name) noexcept {
    return std::ranges::find(repository, name) != repository.end();
}

// The `$bq:t` names and qualifiers the reader produces.
constexpr bool is_own_name(std::string_view name) noexcept {
    return name.starts_with('!') || name == types::bytes || is_repository_name(name);
}

} // namespace bq::format::yaml::detail::names
