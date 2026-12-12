#pragma once

#include <bq/format/detail/text_check.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bq::format::detail {

// YAML and TOML, JSON, XML.
enum class ascii_escape_syntax { u_and_long_u, utf16_u, xml_hex_reference };

// The longest `\u` form of one character: `\uXXXX`, or `\UXXXXXXXX` with `ascii`.
constexpr std::size_t max_u_escaped_character_size(bool ascii) noexcept {
    return ascii ? 10 : 6;
}

// The escape of the character at `at`: empty for ASCII; `text_size()` 0 when ill-formed.
class ascii_escape {
public:
    constexpr ascii_escape(std::string_view text, std::size_t at,
                           ascii_escape_syntax syntax) noexcept {
        auto const lead = static_cast<unsigned char>(text[at]);
        if (lead < 0x80) {
            text_size_ = 1;
            return;
        }
        text_size_ = utf8_sequence_size(text, at);
        if (text_size_ == 0) {
            return;
        }
        auto const point = code_point(text.substr(at, text_size_));
        switch (syntax) {
        case ascii_escape_syntax::u_and_long_u:
            if (point > 0xFFFF) {
                put("\\U");
                put_hex(point, 8, upper_digits);
            } else {
                put("\\u");
                put_hex(point, 4, upper_digits);
            }
            break;
        case ascii_escape_syntax::utf16_u:
            if (point > 0xFFFF) {
                auto const offset = point - 0x10000;
                put("\\u");
                put_hex(0xD800 + (offset >> 10), 4, lower_digits);
                put("\\u");
                put_hex(0xDC00 + (offset & 0x3FF), 4, lower_digits);
            } else {
                put("\\u");
                put_hex(point, 4, lower_digits);
            }
            break;
        case ascii_escape_syntax::xml_hex_reference:
            put("&#x");
            put_hex(point, point > 0xFFFF ? (point > 0xFFFFF ? 6 : 5) : 4, upper_digits);
            put(";");
            break;
        }
    }

    constexpr std::size_t text_size() const noexcept { return text_size_; }

    constexpr std::string_view written() const noexcept { return {buffer_.data(), size_}; }

    static constexpr std::size_t max_written_size = 12;

private:
    static constexpr std::string_view upper_digits = "0123456789ABCDEF";
    static constexpr std::string_view lower_digits = "0123456789abcdef";

    static constexpr std::uint32_t code_point(std::string_view sequence) noexcept {
        auto const lead = static_cast<unsigned char>(sequence[0]);
        std::uint32_t point = sequence.size() == 2   ? lead & 0x1Fu
                              : sequence.size() == 3 ? lead & 0x0Fu
                                                     : lead & 0x07u;
        for (std::size_t i = 1; i < sequence.size(); ++i) {
            point = (point << 6) | (static_cast<unsigned char>(sequence[i]) & 0x3Fu);
        }
        return point;
    }

    constexpr void put(std::string_view text) noexcept {
        for (auto const c : text) {
            buffer_[size_++] = c;
        }
    }

    constexpr void put_hex(std::uint32_t value, int digits, std::string_view alphabet) noexcept {
        for (int shift = (digits - 1) * 4; shift >= 0; shift -= 4) {
            buffer_[size_++] = alphabet[(value >> shift) & 0xF];
        }
    }

    std::array<char, max_written_size> buffer_{};
    std::size_t size_ = 0;
    std::size_t text_size_ = 0;
};

} // namespace bq::format::detail
