#pragma once

#include <bq/format/detail/ascii_escape.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace bq::format::yaml::detail {

inline constexpr std::size_t max_implicit_key_size = 1024;

using format::detail::is_text;

// One character of a double-quoted scalar: its size in the text and its escape, or an empty
// escape when it is written raw.
class quoted_character {
public:
    constexpr quoted_character(std::size_t text_size, std::string_view escape) noexcept
        : text_size(text_size) {
        std::ranges::copy(escape, buffer_.begin());
        escape_size_ = escape.size();
    }

    std::size_t text_size;

    constexpr std::string_view escape() const noexcept { return {buffer_.data(), escape_size_}; }

    constexpr std::size_t written_size() const noexcept {
        return escape_size_ == 0 ? text_size : escape_size_;
    }

private:
    std::array<char, format::detail::ascii_escape::max_written_size> buffer_{};
    std::size_t escape_size_ = 0;
};

// With `ascii`, every other non-ASCII character is escaped as `\u` or `\U`.
constexpr quoted_character quoted_character_at(std::string_view text, std::size_t at,
                                               bool ascii = false) noexcept {
    switch (text[at]) {
    case '\\':
        return {1, "\\\\"};
    case '"':
        return {1, "\\\""};
    case '\b':
        return {1, "\\b"};
    case '\t':
        return {1, "\\t"};
    case '\n':
        return {1, "\\n"};
    case '\f':
        return {1, "\\f"};
    case '\r':
        return {1, "\\r"};
    default:
        break;
    }
    auto const size = format::detail::utf8_sequence_size(text, at);
    if (size == 3) {
        auto const sequence = text.substr(at, 3);
        if (sequence == "\xE2\x80\xA8") {
            return {3, "\\L"};
        }
        if (sequence == "\xE2\x80\xA9") {
            return {3, "\\P"};
        }
        if (sequence == format::detail::utf8_byte_order_mark) {
            return {3, "\\uFEFF"};
        }
        if (sequence == "\xEF\xBF\xBE") {
            return {3, "\\uFFFE"};
        }
        if (sequence == "\xEF\xBF\xBF") {
            return {3, "\\uFFFF"};
        }
    }
    if (ascii && size > 1) {
        return {size, format::detail::ascii_escape(
                          text, at, format::detail::ascii_escape_syntax::u_and_long_u)
                          .written()};
    }
    return {size == 0 ? 1 : size, {}};
}

constexpr std::size_t quoted_size(std::string_view text, bool ascii = false) noexcept {
    std::size_t size = 2;
    for (std::size_t at = 0; at < text.size();) {
        auto const character = quoted_character_at(text, at, ascii);
        size += character.written_size();
        at += character.text_size;
    }
    return size;
}

constexpr bool equals_ignoring_case(std::string_view text, std::string_view lower) noexcept {
    return std::ranges::equal(text, lower, [](char c, char l) {
        return (c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c) == l;
    });
}

// Words that the Core schema reads as a bool or a null.
constexpr bool is_core_word(std::string_view text) noexcept {
    constexpr std::array<std::string_view, 3> words = {"true", "false", "null"};
    return std::ranges::any_of(
        words, [&](std::string_view word) { return equals_ignoring_case(text, word); });
}

// Words that only YAML 1.1 reads as a bool.
constexpr bool is_yaml11_word(std::string_view text) noexcept {
    constexpr std::array<std::string_view, 6> words = {"y", "n", "yes", "no", "on", "off"};
    return std::ranges::any_of(
        words, [&](std::string_view word) { return equals_ignoring_case(text, word); });
}

constexpr bool is_typed_word(std::string_view text) noexcept {
    return is_core_word(text) || is_yaml11_word(text);
}

constexpr bool is_plain_character(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.' || c == '/' || c == '-';
}

struct plain_rules {
    std::size_t max_size = 128;
    bool yaml11_words = false;
};

constexpr bool is_plain(std::string_view text, plain_rules rules = {}) noexcept {
    if (text.empty() || (rules.max_size != 0 && text.size() > rules.max_size) ||
        text.back() == ' ') {
        return false;
    }
    auto const first = text.front();
    if (first == '-' || first == '.' || (first >= '0' && first <= '9') || first == ' ') {
        return false;
    }
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == ' ' ? text[at - 1] == ' ' : !is_plain_character(text[at])) {
            return false;
        }
    }
    return rules.yaml11_words ? !is_core_word(text) : !is_typed_word(text);
}

enum class literal_chomping { none, clip, strip };

constexpr literal_chomping literal_style(std::string_view text, bool ascii = false) noexcept {
    if (text.empty() || text.front() == ' ' || text.front() == '\n' ||
        text.find('\n') == std::string_view::npos || text.find(" \n") != std::string_view::npos ||
        text.ends_with("\n\n")) {
        return literal_chomping::none;
    }
    for (std::size_t at = 0; at < text.size();) {
        auto const character = quoted_character_at(text, at, ascii);
        if (!character.escape().empty() && text[at] != '\n' && text[at] != '"' &&
            text[at] != '\\') {
            return literal_chomping::none;
        }
        at += character.text_size;
    }
    return text.back() == '\n' ? literal_chomping::clip : literal_chomping::strip;
}

// After a tag, words and Core tokens are plain too: the tag gives the type.
constexpr bool is_plain_when_tagged(std::string_view text, plain_rules rules = {}) noexcept {
    return !text.empty() &&
           (is_plain(text, rules) || is_typed_word(text) || !core_type(text).empty());
}

} // namespace bq::format::yaml::detail
