#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/toml/detail/scalar.hpp>
#include <bq/format/toml/error.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace bq::detail::toml {

struct scalar_token {
    std::string_view text;
    scalar_type type;
};

struct failure {
    bq::toml::read_errc errc;
    std::size_t offset;
};

constexpr bool is_bare_key_character(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '-';
}

constexpr bool is_token_character(char c) noexcept {
    return is_bare_key_character(c) || c == '+' || c == '.' || c == ':';
}

constexpr bool is_disallowed_control(unsigned char c) noexcept {
    return (c < 0x20 && c != '\t') || c == 0x7F;
}

constexpr bool is_blank(char c) noexcept {
    return c == ' ' || c == '\t';
}

inline void append_utf8(std::string& out, std::uint32_t code_point) {
    auto const put = [&](std::uint32_t byte) { out.push_back(static_cast<char>(byte)); };
    if (code_point < 0x80) {
        put(code_point);
    } else if (code_point < 0x800) {
        put(0xC0 | (code_point >> 6));
        put(0x80 | (code_point & 0x3F));
    } else if (code_point < 0x10000) {
        put(0xE0 | (code_point >> 12));
        put(0x80 | ((code_point >> 6) & 0x3F));
        put(0x80 | (code_point & 0x3F));
    } else {
        put(0xF0 | (code_point >> 18));
        put(0x80 | ((code_point >> 12) & 0x3F));
        put(0x80 | ((code_point >> 6) & 0x3F));
        put(0x80 | (code_point & 0x3F));
    }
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
        auto const size = format::utf8_sequence_size(text, at);
        if (size == 0) {
            return at;
        }
        at += size;
    }
    return std::nullopt;
}

class lexer {
public:
    using read_errc = bq::toml::read_errc;

    lexer(std::string_view input, std::size_t at) noexcept : input_(input), at_(at) {}

    bool at_end() const noexcept { return at_ == input_.size(); }

    char peek() const noexcept { return input_[at_]; }

    bool next_is(std::string_view text) const noexcept {
        return input_.substr(at_).starts_with(text);
    }

    std::size_t offset() const noexcept { return at_; }

    std::optional<failure> const& first_failure() const noexcept { return first_failure_; }

    bool consume(char c) noexcept {
        if (at_end() || peek() != c) {
            return false;
        }
        ++at_;
        return true;
    }

    bool expect(char c) noexcept { return consume(c) || fail_here(); }

    void skip_whitespace() noexcept {
        while (!at_end() && is_blank(peek())) {
            ++at_;
        }
    }

    bool newline() noexcept {
        if (consume('\n')) {
            return true;
        }
        if (next_is("\r\n")) {
            at_ += 2;
            return true;
        }
        return false;
    }

    bool comment() noexcept {
        if (!consume('#')) {
            return true;
        }
        while (!at_end() && peek() != '\n' && !next_is("\r\n")) {
            if (is_disallowed_control(static_cast<unsigned char>(peek()))) {
                return fail_here();
            }
            ++at_;
        }
        return true;
    }

    bool line_end() noexcept {
        skip_whitespace();
        return comment() && (at_end() || newline() || fail_here());
    }

    bool blank_space() noexcept {
        while (true) {
            skip_whitespace();
            if (!comment()) {
                return false;
            }
            if (!newline()) {
                return true;
            }
        }
    }

    bool simple_key(std::string& out) {
        out.clear();
        if (!at_end() && (peek() == '"' || peek() == '\'')) {
            ++at_;
            return peek_before() == '"' ? basic_string(out) : literal_string(out);
        }
        auto const start = at_;
        while (!at_end() && is_bare_key_character(peek())) {
            ++at_;
        }
        if (at_ == start) {
            return fail_here();
        }
        out.assign(input_.substr(start, at_ - start));
        return true;
    }

    bool string_value(std::string& out) {
        out.clear();
        if (next_is(R"(""")")) {
            at_ += 3;
            return multi_line_basic_string(out);
        }
        if (next_is("'''")) {
            at_ += 3;
            return multi_line_literal_string(out);
        }
        if (consume('"')) {
            return basic_string(out);
        }
        return expect('\'') && literal_string(out);
    }

    std::optional<scalar_token> token() noexcept {
        auto const start = at_;
        token_run();
        if (is_full_date(input_.substr(start, at_ - start)) && next_is(" ") &&
            at_ + 1 < input_.size() && is_digit(input_[at_ + 1])) {
            ++at_;
            token_run();
        }
        auto const text = input_.substr(start, at_ - start);
        if (text.empty()) {
            fail_here();
            return std::nullopt;
        }
        auto const scan = scan_scalar(text);
        if (!scan.type) {
            fail(read_errc::syntax, start + scan.error_offset);
            return std::nullopt;
        }
        return scalar_token{text, *scan.type};
    }

    bool fail(read_errc errc, std::size_t offset) noexcept {
        if (!first_failure_) {
            first_failure_ = failure{errc, offset};
        }
        return false;
    }

    bool fail_here() noexcept {
        return fail(at_end() ? read_errc::unexpected_end : read_errc::syntax, at_);
    }

private:
    void token_run() noexcept {
        while (!at_end() && is_token_character(peek())) {
            ++at_;
        }
    }

    char peek_before() const noexcept { return input_[at_ - 1]; }

    bool content_character(std::string& out) {
        if (is_disallowed_control(static_cast<unsigned char>(peek()))) {
            return fail_here();
        }
        out.push_back(peek());
        ++at_;
        return true;
    }

    bool basic_string(std::string& out) {
        while (!at_end()) {
            if (consume('"')) {
                return true;
            }
            if (peek() == '\\') {
                if (!escape(out)) {
                    return false;
                }
            } else if (!content_character(out)) {
                return false;
            }
        }
        return fail_here();
    }

    bool literal_string(std::string& out) {
        while (!at_end()) {
            if (consume('\'')) {
                return true;
            }
            if (!content_character(out)) {
                return false;
            }
        }
        return fail_here();
    }

    bool multi_line_basic_string(std::string& out) {
        (void)newline();
        while (!at_end()) {
            if (next_is(R"(""")")) {
                return closing_quotes('"', out);
            }
            if (peek() == '\\') {
                if (!line_ending_backslash() && !escape(out)) {
                    return false;
                }
            } else if (!multi_line_character(out)) {
                return false;
            }
        }
        return fail_here();
    }

    bool multi_line_literal_string(std::string& out) {
        (void)newline();
        while (!at_end()) {
            if (next_is("'''")) {
                return closing_quotes('\'', out);
            }
            if (!multi_line_character(out)) {
                return false;
            }
        }
        return fail_here();
    }

    bool closing_quotes(char quote, std::string& out) {
        std::size_t count = 0;
        while (!at_end() && peek() == quote) {
            ++count;
            ++at_;
        }
        if (count > 5) {
            return fail(read_errc::syntax, at_ - count + 5);
        }
        out.append(count - 3, quote);
        return true;
    }

    bool multi_line_character(std::string& out) {
        if (consume('\n')) {
            out.push_back('\n');
            return true;
        }
        if (next_is("\r\n")) {
            out.append("\r\n");
            at_ += 2;
            return true;
        }
        return content_character(out);
    }

    bool line_ending_backslash() noexcept {
        auto at = at_ + 1;
        while (at < input_.size() && is_blank(input_[at])) {
            ++at;
        }
        auto const rest = input_.substr(at);
        if (!rest.starts_with('\n') && !rest.starts_with("\r\n")) {
            return false;
        }
        at_ = at;
        do {
            skip_whitespace();
        } while (newline());
        return true;
    }

    bool escape(std::string& out) {
        auto const start = at_;
        ++at_;
        if (at_end()) {
            return fail_here();
        }
        char const c = peek();
        ++at_;
        switch (c) {
        case 'b':
            out.push_back('\b');
            return true;
        case 't':
            out.push_back('\t');
            return true;
        case 'n':
            out.push_back('\n');
            return true;
        case 'f':
            out.push_back('\f');
            return true;
        case 'r':
            out.push_back('\r');
            return true;
        case '"':
            out.push_back('"');
            return true;
        case '\\':
            out.push_back('\\');
            return true;
        case 'e':
            out.push_back('\x1B');
            return true;
        case 'x':
            return unicode_escape(start, 2, out);
        case 'u':
            return unicode_escape(start, 4, out);
        case 'U':
            return unicode_escape(start, 8, out);
        default:
            return fail(read_errc::syntax, start);
        }
    }

    bool unicode_escape(std::size_t start, std::size_t digits, std::string& out) {
        std::uint32_t code_point = 0;
        for (std::size_t i = 0; i < digits; ++i) {
            if (at_end()) {
                return fail_here();
            }
            auto const value = hex_digit_value(peek());
            if (value < 0) {
                return fail_here();
            }
            code_point = code_point * 16 + static_cast<std::uint32_t>(value);
            ++at_;
        }
        if ((code_point >= 0xD800 && code_point <= 0xDFFF) || code_point > 0x10FFFF) {
            return fail(read_errc::invalid_text, start);
        }
        append_utf8(out, code_point);
        return true;
    }

    std::string_view input_;
    std::size_t at_;
    std::optional<failure> first_failure_;
};

} // namespace bq::detail::toml
