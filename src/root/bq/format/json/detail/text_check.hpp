#pragma once

#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <string_view>

namespace bq::detail::json {

inline constexpr std::size_t max_text_size = 256;

using object_format::is_c1_control;
using object_format::is_short_escape_control;
using object_format::is_text;
using object_format::utf8_sequence_size;

constexpr bool is_surrogate_sequence(std::string_view text, std::size_t at) noexcept {
    auto const byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    return text.size() - at >= 3 && byte(at) == 0xED && byte(at + 1) >= 0xA0 &&
           byte(at + 1) <= 0xBF && byte(at + 2) >= 0x80 && byte(at + 2) <= 0xBF;
}

// UTF-8, or WTF-8: a lone surrogate as a 3-byte sequence, never a high surrogate followed by a
// low one.
constexpr bool is_wtf8(std::string_view text) noexcept {
    bool after_high_surrogate = false;
    for (std::size_t at = 0; at < text.size();) {
        if (static_cast<unsigned char>(text[at]) < 0x80) {
            ++at;
            after_high_surrogate = false;
            continue;
        }
        if (is_surrogate_sequence(text, at)) {
            bool const high = static_cast<unsigned char>(text[at + 1]) <= 0xAF;
            if (!high && after_high_surrogate) {
                return false;
            }
            after_high_surrogate = high;
            at += 3;
            continue;
        }
        auto const size = utf8_sequence_size(text, at);
        if (size == 0) {
            return false;
        }
        after_high_surrogate = false;
        at += size;
    }
    return true;
}

// The JSON5 number grammar, as the parser reads it: an optional sign, then Infinity, NaN, a hex
// integer, or a decimal with an optional fraction and exponent.
constexpr bool is_number_token(std::string_view text) noexcept {
    auto const is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto const is_hex_digit = [&](char c) {
        return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    };
    std::size_t at = 0;
    auto const digits = [&](auto is_valid) {
        auto const start = at;
        while (at < text.size() && is_valid(text[at])) {
            ++at;
        }
        return at - start;
    };
    auto const next_is = [&](char c) { return at < text.size() && text[at] == c; };
    if (next_is('+') || next_is('-')) {
        ++at;
    }
    auto const rest = text.substr(at);
    if (rest == "Infinity" || rest == "NaN") {
        return true;
    }
    if (rest.starts_with("0x") || rest.starts_with("0X")) {
        at += 2;
        return digits(is_hex_digit) != 0 && at == text.size();
    }
    std::size_t const integer_digits = rest.starts_with('0') ? (++at, 1) : digits(is_digit);
    std::size_t fraction_digits = 0;
    if (next_is('.')) {
        ++at;
        fraction_digits = digits(is_digit);
    }
    if (integer_digits == 0 && fraction_digits == 0) {
        return false;
    }
    if (next_is('e') || next_is('E')) {
        ++at;
        if (next_is('+') || next_is('-')) {
            ++at;
        }
        if (digits(is_digit) == 0) {
            return false;
        }
    }
    return at == text.size();
}

} // namespace bq::detail::json
