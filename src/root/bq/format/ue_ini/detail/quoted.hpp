#pragma once

#include <bq/format/ue_ini/detail/text.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace bq::format::ue_ini::detail {

// The engine decodes into UTF-16 units, where adjacent surrogate halves form one code point.
inline std::string join_surrogate_pairs(std::string text) {
    std::size_t to = 0;
    for (std::size_t at = 0; at < text.size();) {
        if (is_high_surrogate_sequence(text, at) && is_low_surrogate_sequence(text, at + 3)) {
            auto const high = three_byte_code_unit(text, at);
            auto const low = three_byte_code_unit(text, at + 3);
            char buffer[4];
            auto const size =
                encode_utf8(0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00), buffer);
            std::copy_n(buffer, size, text.begin() + to);
            to += size;
            at += 6;
        } else {
            text[to++] = text[at++];
        }
    }
    text.resize(to);
    return text;
}

// The engine's FParse::QuotedString; `text` starts with the opening quote.
class quoted_decoder {
public:
    explicit quoted_decoder(std::string_view text) noexcept : text_(text), at_(1) {}

    std::string decode() && {
        while (at_ < text_.size() && text_[at_] != '"') {
            if (text_[at_] == '\\') {
                escape();
            } else {
                out_ += text_[at_++];
            }
        }
        return join_surrogate_pairs(std::move(out_));
    }

private:
    void escape() {
        ++at_;
        if (at_ == text_.size()) {
            out_ += '\\';
            return;
        }
        char const c = text_[at_];
        if (auto const unit = short_escape_unit(c)) {
            out_ += unit;
            ++at_;
        } else if (is_octal_digit(c)) {
            append_unit(parse_number(8, 3));
        } else if (c == 'x' && is_hex_digit_at(at_ + 1)) {
            ++at_;
            append_unit(parse_number(16, text_.size()));
        } else if (c == 'u' && is_hex_digit_at(at_ + 1)) {
            ++at_;
            append_unit(parse_number(16, 4));
        } else if (c == 'U' && is_hex_digit_at(at_ + 1)) {
            ++at_;
            auto const code_point = parse_number(16, 8);
            if (code_point > 0x10FFFF || (code_point >= 0xD800 && code_point <= 0xDFFF)) {
                out_ += '?';
            } else {
                append_utf8(out_, code_point);
            }
        } else {
            out_ += '\\';
            out_ += c;
            ++at_;
        }
    }

    static constexpr bool is_octal_digit(char c) noexcept { return c >= '0' && c <= '7'; }

    bool is_hex_digit_at(std::size_t at) const noexcept {
        return at < text_.size() && digit_value(text_[at]) < 16;
    }

    // Saturates as the engine's Strtoi does on Windows, where `long` has 32 bits.
    std::uint32_t parse_number(std::uint32_t base, std::size_t max_count) noexcept {
        constexpr std::uint32_t long_max = 0x7FFF'FFFF;
        std::uint32_t value = 0;
        for (std::size_t count = 0; count < max_count && at_ < text_.size(); ++count) {
            auto const digit = digit_value(text_[at_]);
            if (digit >= base) {
                break;
            }
            value = value > (long_max - digit) / base ? long_max : value * base + digit;
            ++at_;
        }
        return value;
    }

    static constexpr std::uint32_t digit_value(char c) noexcept {
        if (c >= '0' && c <= '9') {
            return static_cast<std::uint32_t>(c - '0');
        }
        if (c >= 'a' && c <= 'f') {
            return static_cast<std::uint32_t>(c - 'a' + 10);
        }
        if (c >= 'A' && c <= 'F') {
            return static_cast<std::uint32_t>(c - 'A' + 10);
        }
        return 16;
    }

    void append_unit(std::uint32_t unit) { append_utf8(out_, unit & 0xFFFF); }

    static constexpr char short_escape_unit(char letter) noexcept {
        if (letter == '\'') {
            return '\'';
        }
        for (auto const escape : short_escapes) {
            if (escape.letter == letter) {
                return escape.unit;
            }
        }
        return 0;
    }

    std::string_view text_;
    std::size_t at_;
    std::string out_;
};

inline std::string decode_quoted(std::string_view text) {
    return quoted_decoder(text).decode();
}

} // namespace bq::format::ue_ini::detail
