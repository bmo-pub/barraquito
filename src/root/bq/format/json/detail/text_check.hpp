#pragma once

#include <bq/format/detail/text_check.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace bq::detail::json {

inline constexpr std::size_t max_text_size = 16 * 1024;

using format::is_c1_control;
using format::is_short_escape_control;
using format::is_text;
using format::utf8_sequence_size;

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

// The end of the run of decimal digits that starts at `at`. Tests 8 bytes per step at run time.
constexpr std::size_t decimal_digits_end(std::string_view text, std::size_t at) noexcept {
    if !consteval {
        if constexpr (std::endian::native == std::endian::little) {
            constexpr std::uint64_t ones = 0x0101010101010101;
            constexpr std::uint64_t highs = 0x8080808080808080;
            while (text.size() - at >= 8) {
                std::uint64_t word;
                std::memcpy(&word, text.data() + at, 8);
                auto const low = word & ~highs;
                auto const below = ~((low | highs) - ones * '0') & highs;
                auto const above = (low + ones * (0x80 - '9' - 1)) & highs;
                auto const non_digits = (word & highs) | below | above;
                if (non_digits != 0) {
                    return at + static_cast<std::size_t>(std::countr_zero(non_digits) / 8);
                }
                at += 8;
            }
        }
    }
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
        ++at;
    }
    return at;
}

// The JSON5 number grammar, as the parser reads it: an optional sign, then Infinity, NaN, a hex
// integer, or a decimal with an optional fraction and exponent.
constexpr bool is_number_token(std::string_view text) noexcept {
    std::size_t at = 0;
    auto const next_is = [&](char c) { return at < text.size() && text[at] == c; };
    auto const digits = [&] {
        auto const start = at;
        at = decimal_digits_end(text, at);
        return at - start;
    };
    if (next_is('+') || next_is('-')) {
        ++at;
    }
    auto const rest = text.substr(at);
    if (rest.starts_with("0x") || rest.starts_with("0X")) {
        auto const is_hex_digit = [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        };
        return rest.size() > 2 && std::ranges::all_of(rest.substr(2), is_hex_digit);
    }
    std::size_t const integer_digits = rest.starts_with('0') ? (++at, 1) : digits();
    std::size_t fraction_digits = 0;
    if (next_is('.')) {
        ++at;
        fraction_digits = digits();
    }
    if (integer_digits == 0 && fraction_digits == 0) {
        return rest == "Infinity" || rest == "NaN";
    }
    if (next_is('e') || next_is('E')) {
        ++at;
        if (next_is('+') || next_is('-')) {
            ++at;
        }
        if (digits() == 0) {
            return false;
        }
    }
    return at == text.size();
}

} // namespace bq::detail::json
