#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/line_ending.hpp>
#include <bq/format/ue_ini/detail/text.hpp>
#include <bq/format/ue_ini/error.hpp>

#include <cstddef>
#include <ranges>
#include <string_view>

namespace bq::format::ue_ini::detail {

constexpr bool is_noncharacter_ffff(std::string_view text, std::size_t at) noexcept {
    return text.size() - at >= 3 && text[at] == '\xEF' && text[at + 1] == '\xBF' &&
           (text[at + 2] == '\xBE' || text[at + 2] == '\xBF');
}

constexpr bool is_escaped_control(char c) noexcept {
    auto const byte = static_cast<unsigned char>(c);
    return (byte < 0x20 && c != '\t') || byte == 0x7F;
}

constexpr bool is_valid_name(std::string_view name) noexcept {
    for (std::size_t at = 0; at < name.size(); ++at) {
        char const c = name[at];
        if (c == '\r' || c == '\n' || c == '\0' || c == '"' || c == '{' || c == '}' ||
            name.substr(at).starts_with("//") || is_surrogate_sequence(name, at) ||
            is_noncharacter_ffff(name, at)) {
            return false;
        }
    }
    return true;
}

constexpr bool is_valid_key(std::string_view key) noexcept {
    return is_valid_name(key) && !key.contains('=') && !key.starts_with(';') &&
           !key.starts_with('[') && !starts_with_white_space(key) && !ends_with_white_space(key);
}

// FConfigFile::ShouldExportQuotedString: quotes toggle, and `\` escapes only inside quotes.
constexpr bool engine_exports_quoted(std::string_view value) noexcept {
    if (value.starts_with('"') || value.ends_with('\\')) {
        return true;
    }
    bool quoted = false;
    bool escaped = false;
    for (std::size_t at = 0; at < value.size(); ++at) {
        char const c = value[at];
        if (c == '"' && !escaped) {
            quoted = !quoted;
        }
        escaped = c == '\\' && quoted && !escaped;
        if (!quoted && (c == '{' || c == '}' || value.substr(at).starts_with("//"))) {
            return true;
        }
    }
    return false;
}

constexpr bool needs_quoting(std::string_view value) noexcept {
    if (value.empty()) {
        return false;
    }
    if (starts_with_white_space(value) || ends_with_white_space(value) ||
        engine_exports_quoted(value)) {
        return true;
    }
    for (std::size_t at = 0; at < value.size(); ++at) {
        if (is_escaped_control(value[at]) || is_surrogate_sequence(value, at) ||
            is_noncharacter_ffff(value, at)) {
            return true;
        }
    }
    return false;
}

constexpr char short_escape_letter(char unit) noexcept {
    for (auto const escape : short_escapes) {
        if (escape.unit == unit) {
            return escape.letter;
        }
    }
    return 0;
}

template <class Sink>
class emitter {
public:
    using errc = bq::format::ue_ini::write_errc;

    emitter(Sink& sink, format::line_ending line_ending) noexcept
        : sink_(sink), line_end_(line_ending == format::line_ending::crlf ? "\r\n" : "\n") {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        return check(root) && emit(root);
    }

    errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    template <class Tree>
    bool check(Tree const& root) noexcept {
        if (!root.payload().empty()) {
            return fail(errc::invalid_value, root);
        }
        for (auto const& [name, section] : root.children()) {
            if (!section.payload().empty()) {
                return fail(errc::invalid_value, section);
            }
            if (!is_wtf8(name)) {
                return fail(errc::invalid_text, section);
            }
            if (!is_valid_name(name)) {
                return fail(errc::invalid_value, section);
            }
            for (auto const& [key, entry] : section.children()) {
                auto const value = bq::format::detail::payload_text(entry.payload());
                if (!std::ranges::empty(entry.children())) {
                    return fail(errc::invalid_value, entry);
                }
                if (!is_wtf8(key) || !is_wtf8(value)) {
                    return fail(errc::invalid_text, entry);
                }
                if (!is_valid_key(key)) {
                    return fail(errc::invalid_value, entry);
                }
            }
        }
        return true;
    }

    template <class Tree>
    bool emit(Tree const& root) {
        for (auto const& [name, section] : root.children()) {
            if (!put("[") || !put(name) || !put("]") || !put(line_end_)) {
                return false;
            }
            for (auto const& [key, entry] : section.children()) {
                if (!put(key) || !put("=") ||
                    !put_value(bq::format::detail::payload_text(entry.payload())) ||
                    !put(line_end_)) {
                    return false;
                }
            }
            if (!put(line_end_)) {
                return false;
            }
        }
        return true;
    }

    bool put(std::string_view text) { return sink_.put_run(text.begin(), text.end()); }

    bool put_value(std::string_view value) {
        if (!needs_quoting(value)) {
            return put(value);
        }
        if (!put("\"")) {
            return false;
        }
        for (std::size_t at = 0; at < value.size();) {
            if (!put_escaped(value, at)) {
                return false;
            }
        }
        return put("\"");
    }

    bool put_escaped(std::string_view value, std::size_t& at) {
        char const c = value[at];
        if (is_surrogate_sequence(value, at) || is_noncharacter_ffff(value, at)) {
            auto const code_unit = three_byte_code_unit(value, at);
            at += 3;
            constexpr std::string_view hex = "0123456789ABCDEF";
            char const escape[] = {'\\',
                                   'u',
                                   hex[code_unit >> 12],
                                   hex[(code_unit >> 8) & 0xF],
                                   hex[(code_unit >> 4) & 0xF],
                                   hex[code_unit & 0xF]};
            return put({escape, sizeof escape});
        }
        ++at;
        if (auto const letter = short_escape_letter(c)) {
            char const escape[] = {'\\', letter};
            return put({escape, sizeof escape});
        }
        if (is_escaped_control(c)) {
            auto const byte = static_cast<unsigned char>(c);
            char const escape[] = {'\\', static_cast<char>('0' + (byte >> 6)),
                                   static_cast<char>('0' + ((byte >> 3) & 7)),
                                   static_cast<char>('0' + (byte & 7))};
            return put({escape, sizeof escape});
        }
        return sink_.put(c);
    }

    template <class Tree>
    bool fail(errc error, Tree const& tree) noexcept {
        error_ = error;
        failed_tree_ = &tree;
        return false;
    }

    Sink& sink_;
    std::string_view line_end_;
    // Every failure stops the write, so an error that `fail` did not set is a full sink.
    errc error_ = errc::sink_full;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::format::ue_ini::detail
