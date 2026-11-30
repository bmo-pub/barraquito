#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/ue_ini/detail/text.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace bq::format::ue_ini::detail {

enum class encoding { utf8, utf16le, utf16be };

struct decoded_unit {
    std::size_t at = 0;
    std::size_t size = 0;
    std::string_view text;
};

struct utf8_sequence {
    std::size_t size = 0;
    bool valid = false;
};

// The engine's CodepointFromUtf8: a bad trailing byte is consumed with its sequence.
constexpr utf8_sequence next_utf8_sequence(std::string_view text, std::size_t at) noexcept {
    auto const byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    auto const lead = byte(at);
    if (lead < 0x80) {
        return {1, true};
    }
    if (lead < 0xC0) {
        return {1, false};
    }
    std::size_t const size = lead < 0xE0   ? 2
                             : lead < 0xF0 ? 3
                             : lead < 0xF8 ? 4
                             : lead < 0xFC ? 5
                                           : 6;
    if (text.size() - at < size) {
        return {text.size() - at, false};
    }
    unsigned long code_point = lead & (0x7Fu >> size);
    for (std::size_t i = 1; i < size; ++i) {
        auto const trailing = byte(at + i);
        if ((trailing & 0xC0) != 0x80) {
            return {i + 1, false};
        }
        code_point = (code_point << 6) | (trailing & 0x3Fu);
    }
    switch (size) {
    case 2:
        return {size, code_point >= 0x80};
    case 3:
        return {size, code_point >= 0x800 && (code_point < 0xD800 || code_point > 0xDFFF) &&
                          code_point < 0xFFFE};
    case 4:
        return {size, code_point >= 0x10000 && code_point <= 0x10FFFF};
    default:
        return {size, false};
    }
}

// Valid UTF-8 units are slices of the input; Emit returns false to stop.
class input_decoder {
public:
    explicit input_decoder(std::string_view input) noexcept : input_(input) {
        auto const starts_with = [&](unsigned char first, unsigned char second) {
            return static_cast<unsigned char>(input[0]) == first &&
                   static_cast<unsigned char>(input[1]) == second;
        };
        if (input.size() >= 2 && input.size() % 2 == 0 && starts_with(0xFF, 0xFE)) {
            encoding_ = encoding::utf16le;
            start_ = 2;
        } else if (input.size() >= 2 && input.size() % 2 == 0 && starts_with(0xFE, 0xFF)) {
            encoding_ = encoding::utf16be;
            start_ = 2;
        } else if (input.starts_with(bq::format::detail::utf8_byte_order_mark)) {
            start_ = 3;
        }
    }

    encoding source_encoding() const noexcept { return encoding_; }
    std::size_t start() const noexcept { return start_; }

    template <class Emit>
    void decode(Emit emit) const {
        if (encoding_ == encoding::utf8) {
            decode_utf8(emit);
        } else {
            decode_utf16(emit);
        }
    }

private:
    template <class Emit>
    void decode_utf8(Emit& emit) const {
        for (std::size_t at = start_; at < input_.size();) {
            auto const sequence = next_utf8_sequence(input_, at);
            auto const text = sequence.valid ? input_.substr(at, sequence.size) : "?";
            if (!emit(decoded_unit{at, sequence.size, text})) {
                return;
            }
            at += sequence.size;
        }
    }

    char16_t utf16_unit(std::size_t at) const noexcept {
        auto const first = static_cast<unsigned char>(input_[at]);
        auto const second = static_cast<unsigned char>(input_[at + 1]);
        return static_cast<char16_t>(encoding_ == encoding::utf16le ? first | (second << 8)
                                                                    : (first << 8) | second);
    }

    template <class Emit>
    void decode_utf16(Emit& emit) const {
        char buffer[4];
        for (std::size_t at = start_; at < input_.size();) {
            char32_t code_point = utf16_unit(at);
            std::size_t size = 2;
            if (code_point >= 0xD800 && code_point <= 0xDBFF && at + 2 < input_.size()) {
                if (auto const low = utf16_unit(at + 2); low >= 0xDC00 && low <= 0xDFFF) {
                    code_point = 0x10000 + ((code_point - 0xD800) << 10) + (low - 0xDC00);
                    size = 4;
                }
            }
            auto const length = encode_utf8(code_point, buffer);
            if (!emit(decoded_unit{at, size, {buffer, length}})) {
                return;
            }
            at += size;
        }
    }

    std::string_view input_;
    encoding encoding_ = encoding::utf8;
    std::size_t start_ = 0;
};

// The decoded text, and a map from its offsets back to input offsets.
class decoded_input {
public:
    explicit decoded_input(std::string_view input) : decoder_(input) {
        text_ = input.substr(decoder_.start());
        bool identical = decoder_.source_encoding() == encoding::utf8;
        if (identical) {
            decoder_.decode([&](decoded_unit const& unit) {
                identical = unit.text.data() == input.data() + unit.at;
                return identical;
            });
        }
        if (!identical) {
            decoder_.decode([&](decoded_unit const& unit) {
                buffer_.append(unit.text);
                return true;
            });
            text_ = buffer_;
            converted_ = true;
        }
    }

    decoded_input(decoded_input const&) = delete;
    decoded_input& operator=(decoded_input const&) = delete;

    std::string_view text() const noexcept { return text_; }

    std::size_t input_offset(std::size_t text_offset) const {
        if (!converted_) {
            return decoder_.start() + text_offset;
        }
        std::size_t decoded = 0;
        std::size_t result = 0;
        decoder_.decode([&](decoded_unit const& unit) {
            result = unit.at + unit.size;
            if (decoded == text_offset) {
                result = unit.at;
                return false;
            }
            decoded += unit.text.size();
            return true;
        });
        return result;
    }

private:
    input_decoder decoder_;
    std::string_view text_;
    std::string buffer_;
    bool converted_ = false;
};

} // namespace bq::format::ue_ini::detail
