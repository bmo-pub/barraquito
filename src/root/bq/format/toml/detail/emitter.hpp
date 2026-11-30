#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/toml/detail/lexer.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace bq::format::toml::detail {

inline constexpr std::size_t max_text_size = 16 * 1024;
inline constexpr std::size_t max_line_content_size = 120;
inline constexpr std::size_t base64_line_size = 76;
inline constexpr std::size_t base64_line_bytes = base64_line_size / 4 * 3;

inline constexpr std::string_view key_separator = " = ";
inline constexpr std::string_view element_separator = ", ";

enum class string_lines { single, multiple };

enum class header_kind { table, array_of_tables };

class basic_string_character {
public:
    basic_string_character(std::string_view text, std::size_t at, string_lines lines) noexcept {
        auto const c = static_cast<unsigned char>(text[at]);
        text_size_ = 1;
        if (auto const short_escape = short_escape_of(c, lines)) {
            escaped(short_escape);
            return;
        }
        if (c == '\t') {
            copied(text, at);
            return;
        }
        if (c < 0x20 || c == 0x7F) {
            constexpr std::string_view digits = "0123456789ABCDEF";
            buffer_ = {'\\', 'u', '0', '0', digits[c >> 4], digits[c & 0xF]};
            size_ = 6;
            return;
        }
        text_size_ =
            c < 0x80 ? 1 : std::max<std::size_t>(1, format::detail::utf8_sequence_size(text, at));
        copied(text, at);
    }

    std::size_t text_size() const noexcept { return text_size_; }

    std::string_view written() const noexcept {
        return source_.empty() ? std::string_view(buffer_.data(), size_) : source_;
    }

private:
    static constexpr char short_escape_of(unsigned char c, string_lines lines) noexcept {
        switch (c) {
        case '"':
            return '"';
        case '\\':
            return '\\';
        case '\b':
            return 'b';
        case '\f':
            return 'f';
        case '\r':
            return 'r';
        case '\n':
            return 'n';
        case '\t':
            return lines == string_lines::single ? 't' : '\0';
        default:
            return '\0';
        }
    }

    void escaped(char c) noexcept {
        buffer_[0] = '\\';
        buffer_[1] = c;
        size_ = 2;
    }

    void copied(std::string_view text, std::size_t at) noexcept {
        source_ = text.substr(at, text_size_);
    }

    std::array<char, 6> buffer_{};
    std::size_t size_ = 0;
    std::string_view source_;
    std::size_t text_size_ = 1;
};

inline std::size_t written_size(std::string_view text, string_lines lines) noexcept {
    std::size_t size = 0;
    for (std::size_t at = 0; at < text.size();) {
        basic_string_character const character(text, at, lines);
        size += character.written().size();
        at += character.text_size();
    }
    return size;
}

constexpr bool is_bare_key(std::string_view name) noexcept {
    return !name.empty() && std::ranges::all_of(name, is_bare_key_character);
}

// A line-ending backslash also removes the white space that follows it, so a line never breaks
// before a space or a tab.
constexpr std::size_t break_before_non_blank(std::string_view text, std::size_t end) noexcept {
    auto at = end;
    while (at > 0 && is_blank(text[at])) {
        do {
            --at;
        } while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);
    }
    if (at > 0) {
        return at;
    }
    at = end;
    while (at < text.size() && is_blank(text[at])) {
        ++at;
    }
    return at;
}

template <class Sink>
class emitter {
public:
    explicit emitter(Sink& sink) : sink_(sink) {}

    bool wrote_anything() const noexcept { return sink_.written() != 0; }

    bool put(char c) { return sink_.put(c); }

    bool put(std::string_view text) { return sink_.put_run(text.begin(), text.end()); }

    bool name(std::string_view text) {
        return is_bare_key(text) ? put(text) : single_line_string(text);
    }

    bool binary_name(std::span<std::byte const> bytes) {
        return put('"') && put(format::detail::markers::binary_key) &&
               sink_.template put_base_encoded<base64>(bytes) && put('"');
    }

    bool string(std::string_view text) {
        if (text.find('\n') == std::string_view::npos &&
            written_size(text, string_lines::single) <= max_line_content_size) {
            return single_line_string(text);
        }
        if (!put(R"(""")") || !put('\n')) {
            return false;
        }
        while (true) {
            auto const line_feed = text.find('\n');
            if (!wrapped_line(text.substr(0, line_feed))) {
                return false;
            }
            if (line_feed == std::string_view::npos) {
                return put(R"(""")");
            }
            if (!put('\n')) {
                return false;
            }
            text.remove_prefix(line_feed + 1);
        }
    }

    bool binary(std::span<std::byte const> bytes) {
        return put(R"({ ")") && put(format::detail::markers::binary) && put(R"(" = )") &&
               base64_string(bytes) && put(" }");
    }

    template <class Path, class WriteName>
    bool header(Path const& path, header_kind kind, WriteName write_name) {
        bool const table = kind == header_kind::table;
        if ((wrote_anything() && !put('\n')) || !put(table ? "[" : "[[")) {
            return false;
        }
        for (std::size_t i = 0; i < path.size(); ++i) {
            if ((i != 0 && !put('.')) || !write_name(path[i])) {
                return false;
            }
        }
        return put(table ? "]" : "]]") && put('\n');
    }

    template <class Children, class WriteElement>
    bool array(Children const& children, bool one_line, WriteElement write_element) {
        if (one_line) {
            if (!put('[')) {
                return false;
            }
            bool first = true;
            for (auto const& [key, child] : children) {
                if ((!first && !put(element_separator)) || !write_element(key, child)) {
                    return false;
                }
                first = false;
            }
            return put(']');
        }
        if (!put('[') || !put('\n')) {
            return false;
        }
        indent_ += 2;
        for (auto const& [key, child] : children) {
            if (!spaces(indent_) || !write_element(key, child) || !put(',') || !put('\n')) {
                return false;
            }
        }
        indent_ -= 2;
        return spaces(indent_) && put(']');
    }

private:
    bool spaces(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            if (!put(' ')) {
                return false;
            }
        }
        return true;
    }

    bool base64_string(std::span<std::byte const> bytes) {
        if (bytes.size() <= base64_line_bytes) {
            return put('"') && sink_.template put_base_encoded<base64>(bytes) && put('"');
        }
        if (!put("'''")) {
            return false;
        }
        for (std::size_t offset = 0; offset < bytes.size(); offset += base64_line_bytes) {
            if (!put('\n') || !sink_.template put_base_encoded<base64>(bytes.subspan(
                                  offset, std::min(base64_line_bytes, bytes.size() - offset)))) {
                return false;
            }
        }
        return put("'''");
    }

    bool single_line_string(std::string_view text) {
        return put('"') && content(text, string_lines::single) && put('"');
    }

    bool content(std::string_view text, string_lines lines) {
        for (std::size_t at = 0; at < text.size();) {
            basic_string_character const character(text, at, lines);
            if (!put(character.written())) {
                return false;
            }
            at += character.text_size();
        }
        return true;
    }

    bool wrapped_line(std::string_view text) {
        while (true) {
            std::size_t line_size = 0;
            std::size_t end = 0;
            while (end < text.size()) {
                basic_string_character const character(text, end, string_lines::multiple);
                if (line_size + character.written().size() > max_line_content_size) {
                    break;
                }
                line_size += character.written().size();
                end += character.text_size();
            }
            auto const line_end = end == text.size() ? end : break_before_non_blank(text, end);
            if (line_end == text.size()) {
                return content(text, string_lines::multiple);
            }
            if (!content(text.substr(0, line_end), string_lines::multiple) || !put('\\') ||
                !put('\n')) {
                return false;
            }
            text.remove_prefix(line_end);
        }
    }

    Sink& sink_;
    std::size_t indent_ = 0;
};

} // namespace bq::format::toml::detail
