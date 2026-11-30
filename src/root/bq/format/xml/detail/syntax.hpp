#pragma once

#include <bq/format/detail/text_check.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string_view>

namespace bq::format::xml::detail {

constexpr bool is_xml_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

constexpr bool is_whitespace_only(std::string_view text) noexcept {
    for (char const c : text) {
        if (!is_xml_space(c)) {
            return false;
        }
    }
    return true;
}

inline bool is_ascii_case_equal(std::string_view a, std::string_view b) noexcept {
    return std::ranges::equal(a, b, [](char x, char y) {
        auto const lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; };
        return lower(x) == lower(y);
    });
}

// A position in `text`, with the steps that start tags and the XML declaration share.
class scanner {
public:
    constexpr explicit scanner(std::string_view text) noexcept : text_(text) {}

    constexpr bool at_end() const noexcept { return at_ == text_.size(); }

    constexpr bool next_is(char c) const noexcept { return !at_end() && text_[at_] == c; }

    constexpr bool skip(char c) noexcept {
        if (!next_is(c)) {
            return false;
        }
        ++at_;
        return true;
    }

    constexpr bool skip(std::string_view word) noexcept {
        if (!text_.substr(at_).starts_with(word)) {
            return false;
        }
        at_ += word.size();
        return true;
    }

    template <class Predicate>
    constexpr std::string_view take_while(Predicate predicate) noexcept {
        auto const begin = at_;
        while (!at_end() && predicate(text_[at_])) {
            ++at_;
        }
        return text_.substr(begin, at_ - begin);
    }

    constexpr bool skip_space() noexcept { return !take_while(is_xml_space).empty(); }

    // A value in `"` or `'`, without its quotes.
    constexpr std::optional<std::string_view> quoted() noexcept {
        if (!next_is('"') && !next_is('\'')) {
            return std::nullopt;
        }
        auto const end = text_.find(text_[at_], at_ + 1);
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        auto const value = text_.substr(at_ + 1, end - at_ - 1);
        at_ = end + 1;
        return value;
    }

private:
    std::string_view text_;
    std::size_t at_ = 0;
};

struct code_point {
    char32_t value;
    std::size_t size;
};

// The UTF-8 sequence at `at`, or nothing when it is not well-formed.
constexpr std::optional<code_point> decode_at(std::string_view text, std::size_t at) noexcept {
    std::size_t const size = format::detail::utf8_sequence_size(text, at);
    if (size == 0) {
        return std::nullopt;
    }
    auto const byte = [&](std::size_t i) { return static_cast<unsigned char>(text[at + i]); };
    char32_t value = size == 1 ? byte(0) : byte(0) & (0x7F >> size);
    for (std::size_t i = 1; i < size; ++i) {
        value = (value << 6) | (byte(i) & 0x3F);
    }
    return code_point{value, size};
}

// XML 1.0 Fifth Edition, production [2] Char.
constexpr bool is_char(char32_t c) noexcept {
    return c == 0x9 || c == 0xA || c == 0xD || (c >= 0x20 && c <= 0xD7FF) ||
           (c >= 0xE000 && c <= 0xFFFD) || (c >= 0x10000 && c <= 0x10FFFF);
}

// Production [4] NameStartChar.
constexpr bool is_name_start_char(char32_t c) noexcept {
    return c == ':' || (c >= 'A' && c <= 'Z') || c == '_' || (c >= 'a' && c <= 'z') ||
           (c >= 0xC0 && c <= 0xD6) || (c >= 0xD8 && c <= 0xF6) || (c >= 0xF8 && c <= 0x2FF) ||
           (c >= 0x370 && c <= 0x37D) || (c >= 0x37F && c <= 0x1FFF) ||
           (c >= 0x200C && c <= 0x200D) || (c >= 0x2070 && c <= 0x218F) ||
           (c >= 0x2C00 && c <= 0x2FEF) || (c >= 0x3001 && c <= 0xD7FF) ||
           (c >= 0xF900 && c <= 0xFDCF) || (c >= 0xFDF0 && c <= 0xFFFD) ||
           (c >= 0x10000 && c <= 0xEFFFF);
}

// Production [4a] NameChar.
constexpr bool is_name_char(char32_t c) noexcept {
    return is_name_start_char(c) || c == '-' || c == '.' || (c >= '0' && c <= '9') || c == 0xB7 ||
           (c >= 0x300 && c <= 0x36F) || (c >= 0x203F && c <= 0x2040);
}

// Production [5] Name (colons allowed).
constexpr bool is_name(std::string_view text) noexcept {
    if (text.empty()) {
        return false;
    }
    for (std::size_t at = 0; at < text.size();) {
        auto const decoded = decode_at(text, at);
        if (!decoded ||
            !(at == 0 ? is_name_start_char(decoded->value) : is_name_char(decoded->value))) {
            return false;
        }
        at += decoded->size;
    }
    return true;
}

// Well-formed UTF-8 holding only Char.
constexpr bool is_chars(std::string_view text) noexcept {
    for (std::size_t at = 0; at < text.size();) {
        auto const decoded = decode_at(text, at);
        if (!decoded || !is_char(decoded->value)) {
            return false;
        }
        at += decoded->size;
    }
    return true;
}

// The size of the well-formed reference at `at` (`&Name;`, `&#[0-9]+;`, `&#x[0-9a-fA-F]+;`, the
// code point a Char), or 0.
constexpr std::size_t reference_size(std::string_view text, std::size_t at) noexcept {
    auto const end = text.find(';', at);
    if (end == std::string_view::npos || text[at] != '&') {
        return 0;
    }
    auto const body = text.substr(at + 1, end - at - 1);
    if (!body.starts_with('#')) {
        return is_name(body) ? body.size() + 2 : 0;
    }
    bool const hex = body.starts_with("#x");
    auto const digits = body.substr(hex ? 2 : 1);
    if (digits.empty()) {
        return 0;
    }
    char32_t value = 0;
    for (char const c : digits) {
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = unsigned(c - '0');
        } else if (hex && c >= 'a' && c <= 'f') {
            digit = unsigned(c - 'a' + 10);
        } else if (hex && c >= 'A' && c <= 'F') {
            digit = unsigned(c - 'A' + 10);
        } else {
            return 0;
        }
        value = value * (hex ? 16 : 10) + digit;
        if (value > 0x10FFFF) {
            return 0;
        }
    }
    return is_char(value) ? body.size() + 2 : 0;
}

enum class raw_check { ok, ill_formed, invalid };

// Only Char, no `<`, and every `&` a well-formed reference. In text, CDATA sections are allowed
// and `]]>` only closes one. Ill-formed UTF-8 comes first.
inline raw_check check_raw(std::string_view text, bool is_text) noexcept {
    if (!format::detail::is_utf8(text)) {
        return raw_check::ill_formed;
    }
    if (!is_chars(text)) {
        return raw_check::invalid;
    }
    constexpr std::string_view cdata_open = "<![CDATA[";
    constexpr std::string_view cdata_close = "]]>";
    for (std::size_t at = 0; at < text.size();) {
        auto const rest = text.substr(at);
        if (is_text && rest.starts_with(cdata_open)) {
            auto const end = text.find(cdata_close, at + cdata_open.size());
            if (end == std::string_view::npos) {
                return raw_check::invalid;
            }
            at = end + cdata_close.size();
        } else if (rest.starts_with('<') || (is_text && rest.starts_with(cdata_close))) {
            return raw_check::invalid;
        } else if (rest.starts_with('&')) {
            auto const size = reference_size(text, at);
            if (size == 0) {
                return raw_check::invalid;
            }
            at += size;
        } else {
            ++at;
        }
    }
    return raw_check::ok;
}

inline raw_check check_raw_text(std::string_view text) noexcept {
    return check_raw(text, true);
}

inline raw_check check_raw_attribute_value(std::string_view value) noexcept {
    return check_raw(value, false);
}

inline raw_check check_comment(std::string_view text) noexcept {
    if (!format::detail::is_utf8(text)) {
        return raw_check::ill_formed;
    }
    if (!is_chars(text) || text.contains("--") || text.ends_with('-')) {
        return raw_check::invalid;
    }
    return raw_check::ok;
}

inline raw_check check_processing_instruction(std::string_view target,
                                              std::string_view data) noexcept {
    if (!format::detail::is_utf8(target) || !format::detail::is_utf8(data)) {
        return raw_check::ill_formed;
    }
    if (!is_name(target) || is_ascii_case_equal(target, "xml") || !is_chars(data) ||
        data.contains("?>")) {
        return raw_check::invalid;
    }
    return raw_check::ok;
}

// `version=Q1.[0-9]+Q (S encoding=QUTF-8Q)? (S standalone=Q(yes|no)Q)?`, `Q` either quote.
inline raw_check check_declaration(std::string_view text) noexcept {
    if (!format::detail::is_utf8(text)) {
        return raw_check::ill_formed;
    }
    scanner scan(text);
    auto const quoted = [&](auto valid) {
        auto const value = scan.quoted();
        return value && valid(*value);
    };
    auto const is_version = [](std::string_view value) {
        return value.size() > 2 && value.starts_with("1.") &&
               std::ranges::all_of(value.substr(2), [](char c) { return c >= '0' && c <= '9'; });
    };
    auto const is_utf8_name = [](std::string_view value) {
        return is_ascii_case_equal(value, "UTF-8");
    };
    auto const is_yes_or_no = [](std::string_view value) {
        return value == "yes" || value == "no";
    };
    if (!scan.skip("version=") || !quoted(is_version)) {
        return raw_check::invalid;
    }
    bool encoding_seen = false;
    bool standalone_seen = false;
    while (!scan.at_end()) {
        if (!scan.skip_space()) {
            return raw_check::invalid;
        }
        if (!encoding_seen && !standalone_seen && scan.skip("encoding=")) {
            encoding_seen = true;
            if (!quoted(is_utf8_name)) {
                return raw_check::invalid;
            }
        } else if (!standalone_seen && scan.skip("standalone=")) {
            standalone_seen = true;
            if (!quoted(is_yes_or_no)) {
                return raw_check::invalid;
            }
        } else {
            return raw_check::invalid;
        }
    }
    return raw_check::ok;
}

} // namespace bq::format::xml::detail
