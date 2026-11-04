#pragma once

#include <bq/base_encoding.hpp>
#include <bq/detail/object_format/events.hpp>
#include <bq/detail/object_format/markers.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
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

    bool bytes(std::span<std::byte const> data) {
        if (!begin_mapping() || !member_name(object_format::markers::binary) || !put('"') ||
            !base64_text(data) || !put('"')) {
            return false;
        }
        state_ = state::after_value;
        return end_mapping();
    }

    O position() && { return std::move(out_); }
    std::size_t written() const noexcept { return written_; }

private:
    enum class state { start, after_open, after_name, after_value };

    static constexpr bool sized = std::sized_sentinel_for<S, O>;
    static constexpr bool checks_capacity_once =
        sized || std::same_as<S, std::unreachable_sentinel_t>;
    static constexpr std::size_t scratch_characters = 256;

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
        return put_run(std::ranges::begin(text), std::ranges::end(text));
    }

    template <class R>
    bool string(R const& text) {
        if (!put('"')) {
            return false;
        }
        auto run = std::ranges::begin(text);
        auto const last = std::ranges::end(text);
        while (true) {
            auto const escape = std::ranges::find_if(run, last, needs_escape);
            if (!put_run(run, escape)) {
                return false;
            }
            if (escape == last) {
                break;
            }
            if (!escaped(*escape)) {
                return false;
            }
            run = std::ranges::next(escape);
        }
        return put('"');
    }

    static constexpr char escape_letter(char c) noexcept {
        switch (c) {
        case '"':
            return '"';
        case '\\':
            return '\\';
        case '\b':
            return 'b';
        case '\f':
            return 'f';
        case '\n':
            return 'n';
        case '\r':
            return 'r';
        case '\t':
            return 't';
        default:
            return '\0';
        }
    }

    static constexpr bool needs_escape(char c) noexcept { return escape_letter(c) != '\0'; }

    bool escaped(char c) { return put('\\') && put(escape_letter(c)); }

    bool base64_text(std::span<std::byte const> data) {
        if constexpr (checks_capacity_once) {
            std::size_t capacity = 0;
            if constexpr (sized) {
                capacity = static_cast<std::size_t>(end_ - out_);
            }
            auto end = base_encode<base64>(data, std::ranges::subrange(std::move(out_), end_));
            if (!end) {
                written_ += capacity;
                return false;
            }
            out_ = std::move(*end);
            written_ += base_encoded_size<base64>(data.size());
            return true;
        } else {
            constexpr auto chunk_bytes = scratch_characters /
                                         static_cast<std::size_t>(base64.group_characters()) *
                                         static_cast<std::size_t>(base64.group_bytes());
            std::array<char, scratch_characters> scratch;
            for (std::size_t offset = 0; offset < data.size(); offset += chunk_bytes) {
                auto const chunk =
                    data.subspan(offset, std::min(chunk_bytes, data.size() - offset));
                auto const end = base_encode<base64>(chunk, scratch);
                if (!put_run(scratch.begin(), *end)) {
                    return false;
                }
            }
            return true;
        }
    }

    template <class I, class Last>
    bool put_run(I first, Last last) {
        if constexpr (checks_capacity_once) {
            auto const size = static_cast<std::size_t>(std::ranges::distance(first, last));
            auto count = size;
            if constexpr (sized) {
                count = std::min(count, static_cast<std::size_t>(end_ - out_));
            }
            out_ = std::ranges::copy_n(std::move(first), static_cast<std::ptrdiff_t>(count),
                                       std::move(out_))
                       .out;
            written_ += count;
            return count == size;
        } else {
            for (; first != last; ++first) {
                if (!put(*first)) {
                    return false;
                }
            }
            return true;
        }
    }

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
