#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace bq::detail::yaml {

inline constexpr std::size_t max_text_size = 16 * 1024;
inline constexpr std::size_t max_plain_size = 128;
inline constexpr std::size_t max_line_content_size = 120;
inline constexpr std::size_t max_implicit_key_size = 1024;

using object_format::is_text;

// One character of a double-quoted scalar: its size in the text and its escape, or an empty
// escape when it is written raw.
struct quoted_character {
    std::size_t text_size;
    std::string_view escape;

    constexpr std::size_t written_size() const noexcept {
        return escape.empty() ? text_size : escape.size();
    }
};

constexpr quoted_character quoted_character_at(std::string_view text, std::size_t at) noexcept {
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
    auto const size = object_format::utf8_sequence_size(text, at);
    if (size == 3) {
        auto const sequence = text.substr(at, 3);
        if (sequence == "\xE2\x80\xA8") {
            return {3, "\\L"};
        }
        if (sequence == "\xE2\x80\xA9") {
            return {3, "\\P"};
        }
        if (sequence == object_format::utf8_byte_order_mark) {
            return {3, "\\uFEFF"};
        }
        if (sequence == "\xEF\xBF\xBE") {
            return {3, "\\uFFFE"};
        }
        if (sequence == "\xEF\xBF\xBF") {
            return {3, "\\uFFFF"};
        }
    }
    return {size == 0 ? 1 : size, {}};
}

constexpr std::size_t quoted_size(std::string_view text) noexcept {
    std::size_t size = 2;
    for (std::size_t at = 0; at < text.size();) {
        auto const character = quoted_character_at(text, at);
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

// Words that YAML 1.1 or the Core schema reads as a bool or a null.
constexpr bool is_typed_word(std::string_view text) noexcept {
    constexpr std::array<std::string_view, 9> words = {"y",   "n",    "yes",   "no",  "on",
                                                       "off", "true", "false", "null"};
    return std::ranges::any_of(
        words, [&](std::string_view word) { return equals_ignoring_case(text, word); });
}

constexpr bool is_plain_character(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.' || c == '/' || c == '-';
}

constexpr bool is_plain(std::string_view text) noexcept {
    if (text.empty() || text.size() > max_plain_size || text.back() == ' ') {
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
    return !is_typed_word(text);
}

enum class literal_chomping { none, clip, strip };

constexpr literal_chomping literal_style(std::string_view text) noexcept {
    if (text.empty() || text.front() == ' ' || text.front() == '\n' ||
        text.find('\n') == std::string_view::npos || text.find(" \n") != std::string_view::npos ||
        text.ends_with("\n\n")) {
        return literal_chomping::none;
    }
    for (std::size_t at = 0; at < text.size();) {
        auto const character = quoted_character_at(text, at);
        if (!character.escape.empty() && text[at] != '\n' && text[at] != '"' && text[at] != '\\') {
            return literal_chomping::none;
        }
        at += character.text_size;
    }
    return text.back() == '\n' ? literal_chomping::clip : literal_chomping::strip;
}

// After a tag, words and Core tokens are plain too: the tag gives the type.
constexpr bool is_plain_when_tagged(std::string_view text) noexcept {
    return !text.empty() && (is_plain(text) || is_typed_word(text) || !core_type(text).empty());
}

} // namespace bq::detail::yaml
