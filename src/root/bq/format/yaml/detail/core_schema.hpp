#pragma once

#include <bq/format/yaml/detail/names.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace bq::format::yaml::detail {

namespace core_schema {

constexpr bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

constexpr bool is_octal_digit(char c) noexcept {
    return c >= '0' && c <= '7';
}

constexpr bool is_hex_digit(char c) noexcept {
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

constexpr bool is_one_of(std::string_view token, auto const& words) noexcept {
    return std::ranges::find(words, token) != std::ranges::end(words);
}

constexpr std::string_view without_sign(std::string_view token) noexcept {
    return !token.empty() && (token.front() == '-' || token.front() == '+') ? token.substr(1)
                                                                            : token;
}

constexpr std::size_t digits_at(std::string_view token, std::size_t at) noexcept {
    auto const rest = token.substr(at);
    return static_cast<std::size_t>(std::ranges::find_if_not(rest, is_digit) - rest.begin());
}

constexpr bool is_prefixed_integer(std::string_view token, std::string_view prefix,
                                   bool (*is_valid_digit)(char) noexcept) noexcept {
    return token.size() > prefix.size() && token.starts_with(prefix) &&
           std::ranges::all_of(token.substr(prefix.size()), is_valid_digit);
}

// [-+]? [0-9]+ | 0o [0-7]+ | 0x [0-9a-fA-F]+
constexpr bool is_integer(std::string_view token) noexcept {
    auto const digits = without_sign(token);
    return (!digits.empty() && std::ranges::all_of(digits, is_digit)) ||
           is_prefixed_integer(token, "0o", is_octal_digit) ||
           is_prefixed_integer(token, "0x", is_hex_digit);
}

// [-+]? ( \. [0-9]+ | [0-9]+ ( \. [0-9]* )? ) ( [eE] [-+]? [0-9]+ )?
// | [-+]? \. (inf|Inf|INF) | \. (nan|NaN|NAN)
constexpr bool is_float(std::string_view token) noexcept {
    constexpr std::array<std::string_view, 3> infinities = {".inf", ".Inf", ".INF"};
    constexpr std::array<std::string_view, 3> not_numbers = {".nan", ".NaN", ".NAN"};
    auto const number = without_sign(token);
    if (is_one_of(number, infinities) || is_one_of(token, not_numbers)) {
        return true;
    }
    auto at = digits_at(number, 0);
    auto const integer_digits = at;
    std::size_t fraction_digits = 0;
    if (at < number.size() && number[at] == '.') {
        fraction_digits = digits_at(number, at + 1);
        at += 1 + fraction_digits;
    }
    if (integer_digits == 0 && fraction_digits == 0) {
        return false;
    }
    if (at < number.size() && (number[at] == 'e' || number[at] == 'E')) {
        auto const exponent = without_sign(number.substr(at + 1));
        return !exponent.empty() && std::ranges::all_of(exponent, is_digit);
    }
    return at == number.size();
}

} // namespace core_schema

// The Interop type that the YAML 1.2.2 Core schema gives a plain scalar, or an empty name for a
// string. An integer token reads as int, not float.
constexpr std::string_view core_type(std::string_view token) noexcept {
    namespace types = names::types;
    constexpr std::array<std::string_view, 5> nulls = {"", "~", "null", "Null", "NULL"};
    constexpr std::array<std::string_view, 6> booleans = {"true",  "True",  "TRUE",
                                                          "false", "False", "FALSE"};
    if (core_schema::is_one_of(token, nulls)) {
        return types::null;
    }
    if (core_schema::is_one_of(token, booleans)) {
        return types::boolean;
    }
    if (core_schema::is_integer(token)) {
        return types::integer;
    }
    if (core_schema::is_float(token)) {
        return types::floating;
    }
    return {};
}

} // namespace bq::format::yaml::detail
