#pragma once

#include <bq/format/toml/detail/scalar.hpp>

#include <optional>
#include <string_view>

// ADR 0022, 0030.
namespace bq::format::toml::detail::names {

namespace types {
inline constexpr std::string_view integer = "int";
inline constexpr std::string_view floating = "float";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view date_time = "datetime";
inline constexpr std::string_view date = "date";
inline constexpr std::string_view time = "time";
inline constexpr std::string_view string = "str";
} // namespace types

namespace qualifiers {
inline constexpr std::string_view inline_table = "";
inline constexpr std::string_view dotted_table = ".";
inline constexpr std::string_view header_table = "[]";
inline constexpr std::string_view array = "";
inline constexpr std::string_view array_of_tables = "[]";
} // namespace qualifiers

constexpr std::string_view type_name(scalar_type type) noexcept {
    switch (type) {
    case scalar_type::integer:
        return types::integer;
    case scalar_type::floating:
        return types::floating;
    case scalar_type::boolean:
        return types::boolean;
    case scalar_type::offset_date_time:
    case scalar_type::local_date_time:
        return types::date_time;
    case scalar_type::local_date:
        return types::date;
    case scalar_type::local_time:
        return types::time;
    }
    return types::string;
}

constexpr bool is_typed_name(std::string_view name) noexcept {
    return name == types::integer || name == types::floating || name == types::boolean ||
           name == types::date_time || name == types::date || name == types::time;
}

} // namespace bq::format::toml::detail::names
