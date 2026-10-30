#pragma once

#include <bq/detail/object_format/events.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::detail::json {

enum class parse_errc { syntax, unexpected_end, depth_limit, builder };

struct position {
    std::size_t offset = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct parse_failure {
    parse_errc errc;
    position at;
};

inline constexpr std::size_t scratch_reserve = 256;

inline constexpr std::array<std::string_view, 2> line_separators = {
    "\xE2\x80\xA8",
    "\xE2\x80\xA9",
};

inline constexpr std::array<std::string_view, 19> wide_spaces = {
    "\xC2\xA0",     "\xE1\x9A\x80", "\xE2\x80\x80", "\xE2\x80\x81", "\xE2\x80\x82",
    "\xE2\x80\x83", "\xE2\x80\x84", "\xE2\x80\x85", "\xE2\x80\x86", "\xE2\x80\x87",
    "\xE2\x80\x88", "\xE2\x80\x89", "\xE2\x80\x8A", "\xE2\x80\xA8", "\xE2\x80\xA9",
    "\xE2\x80\xAF", "\xE2\x81\x9F", "\xE3\x80\x80", "\xEF\xBB\xBF",
};

template <class I, class S, class Builder>
class parser {
    static constexpr bool contiguous = std::is_same_v<I, char const*>;

public:
    parser(I it, S end, Builder& builder, std::size_t max_depth)
        : it_(std::move(it)), end_(std::move(end)), builder_(builder), max_depth_(max_depth) {
        if constexpr (contiguous) {
            first_ = it_;
        }
        scratch_.reserve(scratch_reserve);
    }

    bool parse() {
        if (!white_space() || !value() || !white_space()) {
            return false;
        }
        return (at_end() || fail(parse_errc::syntax)) && event(builder_.end_of_input());
    }

    parse_failure const& failure() const noexcept { return failure_; }

private:
    using token_kind = object_format::token_kind;

    bool at_end() const { return it_ == end_; }

    char peek() const { return *it_; }

    bool next_is(char c) const { return !at_end() && peek() == c; }

    static bool is_digit(char c) { return c >= '0' && c <= '9'; }

    static bool is_name_start(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '$' || c == '_';
    }

    static bool is_ascii_space(char c) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
    }

    static bool is_hex_digit(char c) { return hex_digit(c) >= 0; }

    static bool is_wide_space_lead(char c) {
        return c == '\xC2' || c == '\xE1' || c == '\xE2' || c == '\xE3' || c == '\xEF';
    }

    static bool is_high_byte(char c) { return static_cast<unsigned char>(c) >= 0x80; }

    void advance() {
        if constexpr (!contiguous) {
            if (peek() == '\n') {
                ++counted_.line;
                counted_.column = 1;
            } else {
                ++counted_.column;
            }
            ++counted_.offset;
        }
        ++it_;
    }

    // Contiguous input is not counted while reading: its position is the offset alone, and line
    // and column are found from the offset when an error is returned.
    position here() const {
        if constexpr (contiguous) {
            return {.offset = static_cast<std::size_t>(it_ - first_)};
        } else {
            return counted_;
        }
    }

    position located(position at) const {
        if constexpr (contiguous) {
            std::string_view const before(first_, at.offset);
            auto const last_line_feed = before.rfind('\n');
            at.line = 1 + static_cast<std::size_t>(std::ranges::count(before, '\n'));
            at.column = last_line_feed == std::string_view::npos ? at.offset + 1
                                                                 : at.offset - last_line_feed;
        }
        return at;
    }

    template <class Plain>
    void skip_while(Plain plain) {
        if constexpr (contiguous) {
            it_ = std::ranges::find_if_not(it_, end_, plain);
        } else {
            while (!at_end() && plain(peek())) {
                advance();
            }
        }
    }

    bool fail(parse_errc errc, position at) {
        failure_ = {errc, located(at)};
        return false;
    }

    bool fail(parse_errc errc) { return fail(errc, here()); }

    bool unexpected() { return fail(at_end() ? parse_errc::unexpected_end : parse_errc::syntax); }

    bool expect(char c) {
        if (!next_is(c)) {
            return unexpected();
        }
        advance();
        return true;
    }

    bool event(bool accepted) { return accepted || fail(parse_errc::builder, token_); }

    // Consumes the input while it continues one of the characters. Returns true when a whole
    // character was consumed; otherwise wide_bytes() holds the bytes consumed.
    bool wide_character(std::span<std::string_view const> characters) {
        wide_size_ = 0;
        while (!at_end()) {
            auto const prefix = wide_bytes();
            char const c = peek();
            if (std::ranges::none_of(characters, [&](std::string_view character) {
                    return character.size() > prefix.size() && character.starts_with(prefix) &&
                           character[prefix.size()] == c;
                })) {
                return false;
            }
            wide_[wide_size_++] = c;
            advance();
            if (std::ranges::find(characters, wide_bytes()) != characters.end()) {
                wide_size_ = 0;
                return true;
            }
        }
        return false;
    }

    std::string_view wide_bytes() const { return {wide_.data(), wide_size_}; }

    // Skips white space and comments. Bytes that only start a wide space stay in pending_.
    bool skip_white_space() {
        pending_ = {};
        while (!at_end()) {
            char const c = peek();
            switch (c) {
            case ' ':
            case '\t':
            case '\n':
            case '\r':
            case '\v':
            case '\f':
                skip_while(is_ascii_space);
                break;
            case '/':
                if (!comment()) {
                    return false;
                }
                break;
            default:
                if (!is_wide_space_lead(c)) {
                    return true;
                }
                pending_at_ = here();
                if (!wide_character(wide_spaces)) {
                    pending_ = wide_bytes();
                    return true;
                }
            }
        }
        return true;
    }

    bool white_space() { return skip_white_space() && (pending_.empty() || unexpected()); }

    bool comment() {
        advance();
        if (next_is('/')) {
            advance();
            line_comment();
            return true;
        }
        if (next_is('*')) {
            advance();
            return block_comment();
        }
        return unexpected();
    }

    void line_comment() {
        while (!at_end()) {
            char const c = peek();
            if (c == '\n' || c == '\r') {
                return;
            }
            if (c != '\xE2') {
                advance();
            } else if (wide_character(line_separators)) {
                return;
            }
        }
    }

    bool block_comment() {
        bool star = false;
        while (!at_end()) {
            char const c = peek();
            advance();
            if (star && c == '/') {
                return true;
            }
            star = c == '*';
        }
        return unexpected();
    }

    bool value() {
        if (at_end()) {
            return unexpected();
        }
        token_ = here();
        switch (peek()) {
        case '{':
            return object();
        case '[':
            return array();
        case '"':
        case '\'':
            return string_value();
        case 't':
            return literal("true", token_kind::true_value);
        case 'f':
            return literal("false", token_kind::false_value);
        case 'n':
            return literal("null", token_kind::null);
        default:
            return number();
        }
    }

    bool enter() {
        if (max_depth_ != 0 && depth_ == max_depth_) {
            return fail(parse_errc::depth_limit, token_);
        }
        ++depth_;
        advance();
        return true;
    }

    bool leave(bool accepted) {
        --depth_;
        advance();
        return event(accepted);
    }

    bool object() {
        if (!enter() || !event(builder_.begin_mapping()) || !skip_white_space()) {
            return false;
        }
        while (true) {
            if (pending_.empty() && next_is('}')) {
                return leave(builder_.end_mapping());
            }
            std::string_view name;
            if (!member_name(name) || !event(builder_.member_name(name)) || !white_space() ||
                !expect(':') || !white_space() || !value() || !white_space()) {
                return false;
            }
            if (next_is('}')) {
                return leave(builder_.end_mapping());
            }
            if (!expect(',') || !skip_white_space()) {
                return false;
            }
        }
    }

    bool array() {
        if (!enter() || !event(builder_.begin_sequence()) || !white_space()) {
            return false;
        }
        while (true) {
            if (next_is(']')) {
                return leave(builder_.end_sequence());
            }
            if (!value() || !white_space()) {
                return false;
            }
            if (next_is(']')) {
                return leave(builder_.end_sequence());
            }
            if (!expect(',') || !white_space()) {
                return false;
            }
        }
    }

    bool literal(std::string_view spelling, token_kind kind) {
        for (char c : spelling) {
            if (!expect(c)) {
                return false;
            }
        }
        return event(builder_.scalar(kind, spelling));
    }

    // Token text is a view into contiguous input until an escape needs decoding; then, and for
    // other input, it is built in scratch_.
    void begin_text(std::string_view consumed = {}) {
        scratch_.clear();
        high_surrogate_ = 0;
        if constexpr (contiguous) {
            start_ = it_ - consumed.size();
            copying_ = false;
        } else {
            scratch_ = consumed;
        }
    }

    void decode() {
        if constexpr (contiguous) {
            if (!copying_) {
                scratch_.assign(start_, it_);
                copying_ = true;
            }
        }
    }

    void keep() {
        flush_high_surrogate();
        if (copying_) {
            scratch_ += peek();
        }
        advance();
    }

    template <class Plain>
    void keep_while(Plain plain) {
        if constexpr (contiguous) {
            auto const run_start = it_;
            skip_while(plain);
            if (it_ != run_start) {
                flush_high_surrogate();
                if (copying_) {
                    scratch_.append(run_start, it_);
                }
            }
        } else {
            while (!at_end() && plain(peek())) {
                keep();
            }
        }
    }

    void keep(std::string_view consumed) {
        flush_high_surrogate();
        if (copying_) {
            scratch_ += consumed;
        }
    }

    void put(char c) {
        flush_high_surrogate();
        scratch_ += c;
    }

    std::string_view text() const {
        if constexpr (contiguous) {
            if (!copying_) {
                return {start_, it_};
            }
        }
        return scratch_;
    }

    bool keep_digits() {
        if (at_end() || !is_digit(peek())) {
            return unexpected();
        }
        keep_while(is_digit);
        return true;
    }

    bool keep_word(std::string_view word) {
        for (char c : word) {
            if (!next_is(c)) {
                return unexpected();
            }
            keep();
        }
        return true;
    }

    bool keep_hex_digits() {
        if (at_end() || !is_hex_digit(peek())) {
            return unexpected();
        }
        keep_while(is_hex_digit);
        return true;
    }

    bool number() {
        begin_text();
        if (next_is('+') || next_is('-')) {
            keep();
        }
        if (at_end()) {
            return unexpected();
        }
        bool valid;
        switch (peek()) {
        case 'I':
            valid = keep_word("Infinity");
            break;
        case 'N':
            valid = keep_word("NaN");
            break;
        case '0':
            keep();
            if (next_is('x') || next_is('X')) {
                keep();
                valid = keep_hex_digits();
            } else {
                valid = fraction_and_exponent(true);
            }
            break;
        case '.':
            valid = fraction_and_exponent(false);
            break;
        default:
            valid = keep_digits() && fraction_and_exponent(true);
        }
        return valid && event(builder_.scalar(token_kind::number, text()));
    }

    bool fraction_and_exponent(bool integer_digits) {
        if (next_is('.')) {
            keep();
            if (!at_end() && is_digit(peek())) {
                keep_digits();
            } else if (!integer_digits) {
                return unexpected();
            }
        }
        if (next_is('e') || next_is('E')) {
            keep();
            if (next_is('+') || next_is('-')) {
                keep();
            }
            return keep_digits();
        }
        return true;
    }

    bool string_value() {
        std::string_view text;
        return string(text) && event(builder_.scalar(token_kind::string, text));
    }

    bool string(std::string_view& text) {
        char const quote = peek();
        advance();
        begin_text();
        auto const plain = [quote](char c) {
            return c != quote && c != '\\' && c != '\n' && c != '\r';
        };
        while (true) {
            keep_while(plain);
            if (at_end()) {
                return unexpected();
            }
            char const c = peek();
            if (c == quote) {
                flush_high_surrogate();
                text = this->text();
                advance();
                return true;
            }
            if (c == '\\') {
                decode();
                advance();
                if (!escape()) {
                    return false;
                }
            } else {
                return fail(parse_errc::syntax);
            }
        }
    }

    bool escape() {
        if (at_end()) {
            return unexpected();
        }
        char const c = peek();
        std::uint32_t unit;
        switch (c) {
        case 'u':
            advance();
            if (!hex(4, unit)) {
                return false;
            }
            code_unit(unit);
            return true;
        case 'x':
            advance();
            if (!hex(2, unit)) {
                return false;
            }
            flush_high_surrogate();
            append_utf8(unit);
            return true;
        case '\n':
            advance();
            return true;
        case '\r':
            advance();
            if (next_is('\n')) {
                advance();
            }
            return true;
        case '\xE2':
            if (!wide_character(line_separators)) {
                keep(wide_bytes());
            }
            return true;
        case '0':
            advance();
            if (!at_end() && is_digit(peek())) {
                return fail(parse_errc::syntax);
            }
            put('\0');
            return true;
        case 'b':
            return short_escape('\b');
        case 'f':
            return short_escape('\f');
        case 'n':
            return short_escape('\n');
        case 'r':
            return short_escape('\r');
        case 't':
            return short_escape('\t');
        case 'v':
            return short_escape('\v');
        default:
            if (is_digit(c)) {
                return fail(parse_errc::syntax);
            }
            keep();
            return true;
        }
    }

    bool short_escape(char decoded) {
        put(decoded);
        advance();
        return true;
    }

    bool member_name(std::string_view& name) {
        token_ = pending_.empty() ? here() : pending_at_;
        if (pending_.empty()) {
            if (at_end()) {
                return unexpected();
            }
            if (peek() == '"' || peek() == '\'') {
                return string(name);
            }
        }
        return unquoted_name(name);
    }

    bool unquoted_name(std::string_view& name) {
        bool const started = !pending_.empty();
        begin_text(pending_);
        bool first = !started;
        while (!at_end()) {
            char const c = peek();
            if (is_name_start(c) || (!first && is_digit(c))) {
                keep();
            } else if (c == '\\') {
                decode();
                advance();
                std::uint32_t unit;
                if (!expect('u') || !hex(4, unit)) {
                    return false;
                }
                code_unit(unit);
            } else if (is_wide_space_lead(c)) {
                decode();
                if (wide_character(wide_spaces)) {
                    break;
                }
                keep(wide_bytes());
            } else if (is_high_byte(c)) {
                keep();
            } else {
                break;
            }
            first = false;
        }
        if (first) {
            return unexpected();
        }
        flush_high_surrogate();
        name = text();
        return true;
    }

    static int hex_digit(char c) {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F') {
            return c - 'A' + 10;
        }
        return -1;
    }

    bool hex(int count, std::uint32_t& unit) {
        unit = 0;
        for (int i = 0; i < count; ++i) {
            if (at_end()) {
                return unexpected();
            }
            int const digit = hex_digit(peek());
            if (digit < 0) {
                return fail(parse_errc::syntax);
            }
            unit = unit << 4 | static_cast<std::uint32_t>(digit);
            advance();
        }
        return true;
    }

    static bool is_high_surrogate(std::uint32_t unit) { return unit >= 0xD800 && unit <= 0xDBFF; }

    static bool is_low_surrogate(std::uint32_t unit) { return unit >= 0xDC00 && unit <= 0xDFFF; }

    void code_unit(std::uint32_t unit) {
        if (high_surrogate_ != 0 && is_low_surrogate(unit)) {
            append_utf8(0x10000 + ((high_surrogate_ - 0xD800) << 10) + (unit - 0xDC00));
            high_surrogate_ = 0;
            return;
        }
        flush_high_surrogate();
        if (is_high_surrogate(unit)) {
            high_surrogate_ = unit;
        } else {
            append_utf8(unit);
        }
    }

    void flush_high_surrogate() {
        if (high_surrogate_ != 0) {
            append_utf8(high_surrogate_);
            high_surrogate_ = 0;
        }
    }

    void append_utf8(std::uint32_t code_point) {
        auto const unit = [](std::uint32_t bits) { return static_cast<char>(bits); };
        if (code_point < 0x80) {
            scratch_ += unit(code_point);
        } else if (code_point < 0x800) {
            scratch_ += unit(0xC0 | code_point >> 6);
            scratch_ += unit(0x80 | (code_point & 0x3F));
        } else if (code_point < 0x10000) {
            scratch_ += unit(0xE0 | code_point >> 12);
            scratch_ += unit(0x80 | (code_point >> 6 & 0x3F));
            scratch_ += unit(0x80 | (code_point & 0x3F));
        } else {
            scratch_ += unit(0xF0 | code_point >> 18);
            scratch_ += unit(0x80 | (code_point >> 12 & 0x3F));
            scratch_ += unit(0x80 | (code_point >> 6 & 0x3F));
            scratch_ += unit(0x80 | (code_point & 0x3F));
        }
    }

    I it_;
    S end_;
    Builder& builder_;
    std::string scratch_;
    [[no_unique_address]] std::conditional_t<contiguous, char const*, std::nullptr_t> start_{};
    bool copying_ = !contiguous;
    std::uint32_t high_surrogate_ = 0;
    std::array<char, 3> wide_{};
    std::size_t wide_size_ = 0;
    std::string_view pending_;
    position pending_at_;
    std::size_t max_depth_;
    std::size_t depth_ = 0;
    [[no_unique_address]] std::conditional_t<contiguous, char const*, std::nullptr_t> first_{};
    [[no_unique_address]] std::conditional_t<contiguous, std::nullptr_t, position> counted_{};
    position token_;
    parse_failure failure_{};
};

} // namespace bq::detail::json
