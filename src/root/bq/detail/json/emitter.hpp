#pragma once

#include <bq/detail/object_format/events.hpp>

#include <cstddef>
#include <ranges>
#include <string_view>
#include <utility>

namespace bq::detail::json {

using object_format::token_kind;

template <class O, class S>
class emitter {
public:
    emitter(O out, S end, std::size_t indent)
        : out_(std::move(out)), end_(std::move(end)), indent_(indent) {}

    bool begin_mapping() { return open('{'); }
    bool end_mapping() { return close('}'); }
    bool begin_sequence() { return open('['); }
    bool end_sequence() { return close(']'); }

    template <std::ranges::forward_range R>
    bool member_name(R&& name) {
        if (!separate() || !string(name) || !put(':') || (indent_ != 0 && !put(' '))) {
            return false;
        }
        state_ = state::after_name;
        return true;
    }

    template <std::ranges::forward_range R>
    bool scalar(token_kind kind, R&& text) {
        if (!separate() || !token(kind, text)) {
            return false;
        }
        state_ = state::after_value;
        return true;
    }

    O position() && { return std::move(out_); }
    std::size_t written() const noexcept { return written_; }

private:
    enum class state { start, after_open, after_name, after_value };

    bool open(char bracket) {
        if (!separate() || !put(bracket)) {
            return false;
        }
        ++depth_;
        state_ = state::after_open;
        return true;
    }

    bool close(char bracket) {
        --depth_;
        if ((state_ != state::after_open && !new_line()) || !put(bracket)) {
            return false;
        }
        state_ = state::after_value;
        return true;
    }

    bool separate() {
        switch (state_) {
        case state::after_value:
            return put(',') && new_line();
        case state::after_open:
            return new_line();
        default:
            return true;
        }
    }

    bool new_line() {
        if (indent_ == 0) {
            return true;
        }
        if (!put('\n')) {
            return false;
        }
        for (std::size_t i = 0; i < depth_ * indent_; ++i) {
            if (!put(' ')) {
                return false;
            }
        }
        return true;
    }

    template <class R>
    bool token(token_kind kind, R const& text) {
        switch (kind) {
        case token_kind::string:
            return string(text);
        case token_kind::number:
            return raw(text);
        case token_kind::true_value:
            return raw(std::string_view("true"));
        case token_kind::false_value:
            return raw(std::string_view("false"));
        case token_kind::null:
            return raw(std::string_view("null"));
        }
        return false;
    }

    template <class R>
    bool raw(R const& text) {
        for (char c : text) {
            if (!put(c)) {
                return false;
            }
        }
        return true;
    }

    template <class R>
    bool string(R const& text) {
        if (!put('"')) {
            return false;
        }
        for (char c : text) {
            if (!character(c)) {
                return false;
            }
        }
        return put('"');
    }

    bool character(char c) {
        switch (c) {
        case '"':
            return escaped('"');
        case '\\':
            return escaped('\\');
        case '\b':
            return escaped('b');
        case '\f':
            return escaped('f');
        case '\n':
            return escaped('n');
        case '\r':
            return escaped('r');
        case '\t':
            return escaped('t');
        default:
            return put(c);
        }
    }

    bool escaped(char c) { return put('\\') && put(c); }

    bool put(char c) {
        if (out_ == end_) {
            return false;
        }
        *out_ = c;
        ++out_;
        ++written_;
        return true;
    }

    O out_;
    S end_;
    std::size_t indent_;
    std::size_t depth_ = 0;
    std::size_t written_ = 0;
    state state_ = state::start;
};

} // namespace bq::detail::json
