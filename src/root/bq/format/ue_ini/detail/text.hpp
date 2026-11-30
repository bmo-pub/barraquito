#pragma once

#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace bq::format::ue_ini::detail {

constexpr bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

constexpr std::string_view trim_trailing_ascii_space(std::string_view text) noexcept {
    while (!text.empty() && is_ascii_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

constexpr std::string_view trim_ascii_space(std::string_view text) noexcept {
    while (!text.empty() && is_ascii_space(text.front())) {
        text.remove_prefix(1);
    }
    return trim_trailing_ascii_space(text);
}

// Unicode White_Space outside ASCII, as UTF-8.
inline constexpr std::string_view unicode_white_space[] = {
    "\xC2\x85",     "\xC2\xA0",     "\xE1\x9A\x80", "\xE2\x80\x80", "\xE2\x80\x81",
    "\xE2\x80\x82", "\xE2\x80\x83", "\xE2\x80\x84", "\xE2\x80\x85", "\xE2\x80\x86",
    "\xE2\x80\x87", "\xE2\x80\x88", "\xE2\x80\x89", "\xE2\x80\x8A", "\xE2\x80\xA8",
    "\xE2\x80\xA9", "\xE2\x80\xAF", "\xE2\x81\x9F", "\xE3\x80\x80",
};

constexpr bool starts_with_white_space(std::string_view text) noexcept {
    if (!text.empty() && is_ascii_space(text.front())) {
        return true;
    }
    for (auto const space : unicode_white_space) {
        if (text.starts_with(space)) {
            return true;
        }
    }
    return false;
}

constexpr bool ends_with_white_space(std::string_view text) noexcept {
    if (!text.empty() && is_ascii_space(text.back())) {
        return true;
    }
    for (auto const space : unicode_white_space) {
        if (text.ends_with(space)) {
            return true;
        }
    }
    return false;
}

constexpr char ascii_lower(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

inline std::string ascii_folded(std::string_view text) {
    std::string folded(text);
    for (char& c : folded) {
        c = ascii_lower(c);
    }
    return folded;
}

constexpr bool is_surrogate_sequence(std::string_view text, std::size_t at,
                                     unsigned char low = 0xA0, unsigned char high = 0xBF) noexcept {
    auto const byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    return text.size() - at >= 3 && byte(at) == 0xED && byte(at + 1) >= low &&
           byte(at + 1) <= high && byte(at + 2) >= 0x80 && byte(at + 2) <= 0xBF;
}

constexpr bool is_high_surrogate_sequence(std::string_view text, std::size_t at) noexcept {
    return is_surrogate_sequence(text, at, 0xA0, 0xAF);
}

constexpr bool is_low_surrogate_sequence(std::string_view text, std::size_t at) noexcept {
    return is_surrogate_sequence(text, at, 0xB0, 0xBF);
}

constexpr char16_t three_byte_code_unit(std::string_view text, std::size_t at) noexcept {
    auto const bits = [&](std::size_t i) { return static_cast<unsigned>(text[i]); };
    return static_cast<char16_t>(((bits(at) & 0x0F) << 12) | ((bits(at + 1) & 0x3F) << 6) |
                                 (bits(at + 2) & 0x3F));
}

constexpr std::size_t encode_utf8(char32_t code_point, char (&out)[4]) noexcept {
    auto const put = [&](std::size_t i, unsigned value) { out[i] = static_cast<char>(value); };
    if (code_point < 0x80) {
        put(0, code_point);
        return 1;
    }
    if (code_point < 0x800) {
        put(0, 0xC0 | (code_point >> 6));
        put(1, 0x80 | (code_point & 0x3F));
        return 2;
    }
    if (code_point < 0x10000) {
        put(0, 0xE0 | (code_point >> 12));
        put(1, 0x80 | ((code_point >> 6) & 0x3F));
        put(2, 0x80 | (code_point & 0x3F));
        return 3;
    }
    put(0, 0xF0 | (code_point >> 18));
    put(1, 0x80 | ((code_point >> 12) & 0x3F));
    put(2, 0x80 | ((code_point >> 6) & 0x3F));
    put(3, 0x80 | (code_point & 0x3F));
    return 4;
}

inline void append_utf8(std::string& out, char32_t code_point) {
    char buffer[4];
    out.append(buffer, encode_utf8(code_point, buffer));
}

struct short_escape {
    char letter;
    char unit;
};

// `\'` is read but never written.
inline constexpr short_escape short_escapes[] = {
    {'\\', '\\'}, {'"', '"'}, {'n', '\n'}, {'r', '\r'}, {'t', '\t'},
};

// WTF-8: UTF-8 plus lone surrogates in their 3-byte form; a high surrogate followed by a low one
// must be written as one 4-byte sequence instead.
constexpr bool is_wtf8(std::string_view text) noexcept {
    for (std::size_t at = 0; at < text.size();) {
        if (is_surrogate_sequence(text, at)) {
            if (is_high_surrogate_sequence(text, at) && is_low_surrogate_sequence(text, at + 3)) {
                return false;
            }
            at += 3;
            continue;
        }
        auto const size = bq::format::detail::utf8_sequence_size(text, at);
        if (size == 0) {
            return false;
        }
        at += size;
    }
    return true;
}

} // namespace bq::format::ue_ini::detail
