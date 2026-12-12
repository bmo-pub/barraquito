#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

namespace bq::format::detail {

inline constexpr std::string_view utf8_byte_order_mark = "\xEF\xBB\xBF";

// Native text: well-formed UTF-8 whose only control characters are \b \t \n \f \r.
constexpr bool is_short_escape_control(unsigned char c) noexcept {
    return c == '\b' || c == '\t' || c == '\n' || c == '\f' || c == '\r';
}

constexpr bool is_c1_control(std::string_view text, std::size_t at) noexcept {
    return static_cast<unsigned char>(text[at]) == 0xC2 &&
           static_cast<unsigned char>(text[at + 1]) <= 0x9F;
}

constexpr std::size_t utf8_sequence_size(std::string_view text, std::size_t at) noexcept {
    auto const byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    auto const lead = byte(at);
    std::size_t size;
    unsigned char low = 0x80;
    unsigned char high = 0xBF;
    if (lead < 0x80) {
        return 1;
    } else if (lead >= 0xC2 && lead <= 0xDF) {
        size = 2;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        size = 3;
        low = lead == 0xE0 ? 0xA0 : 0x80;
        high = lead == 0xED ? 0x9F : 0xBF;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        size = 4;
        low = lead == 0xF0 ? 0x90 : 0x80;
        high = lead == 0xF4 ? 0x8F : 0xBF;
    } else {
        return 0;
    }
    if (text.size() - at < size || byte(at + 1) < low || byte(at + 1) > high) {
        return 0;
    }
    for (std::size_t i = 2; i < size; ++i) {
        if (byte(at + i) < 0x80 || byte(at + i) > 0xBF) {
            return 0;
        }
    }
    return size;
}

constexpr bool is_ascii(std::string_view text) noexcept {
    return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

constexpr bool is_text(std::string_view text) noexcept {
    for (std::size_t at = 0; at < text.size();) {
        auto const c = static_cast<unsigned char>(text[at]);
        if (c >= 0x20 && c < 0x7F) {
            ++at;
            continue;
        }
        if ((c < 0x20 && !is_short_escape_control(c)) || c == 0x7F) {
            return false;
        }
        auto const size = utf8_sequence_size(text, at);
        if (size == 0 || (size == 2 && is_c1_control(text, at))) {
            return false;
        }
        at += size;
    }
    return true;
}

// Skips ASCII 8 bytes per step, so a valid file costs about one extra read.
inline std::optional<std::size_t> first_invalid_utf8(std::string_view text) noexcept {
    constexpr std::uint64_t high_bits = 0x8080808080808080;
    std::size_t at = 0;
    while (at < text.size()) {
        if (text.size() - at >= sizeof(std::uint64_t)) {
            std::uint64_t word;
            std::memcpy(&word, text.data() + at, sizeof word);
            if ((word & high_bits) == 0) {
                at += sizeof word;
                continue;
            }
        }
        auto const size = utf8_sequence_size(text, at);
        if (size == 0) {
            return at;
        }
        at += size;
    }
    return std::nullopt;
}

inline bool is_utf8(std::string_view text) noexcept {
    return !first_invalid_utf8(text);
}

} // namespace bq::format::detail
