#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/json/detail/token_kind.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <ranges>
#include <span>
#include <string_view>

namespace bq::format::json::detail {

// Native strings are text that needs only short escapes. WTF-8 strings may also hold other
// control characters and lone surrogates, written as \uXXXX.
enum class string_escapes { short_only, wtf8 };

template <class Sink, string_escapes Escapes = string_escapes::short_only>
class emitter {
public:
    static constexpr std::size_t max_text_size = 16 * 1024;

    emitter(Sink& sink, std::size_t indent) : sink_(sink), indent_(indent) {}

    bool begin_mapping() { return open('{'); }
    bool end_mapping() { return close('}'); }
    bool begin_sequence() { return open('['); }
    bool end_sequence() { return close(']'); }

    template <std::ranges::forward_range R>
    bool member_name(R&& name) {
        return separate() && string(name) && name_separator();
    }

    bool binary_name(std::span<std::byte const> key) {
        return separate() && put('"') && raw(format::detail::markers::binary_key) &&
               sink_.template put_base_encoded<base64>(key) && put('"') && name_separator();
    }

    template <std::ranges::forward_range R>
    bool scalar(token_kind kind, R&& text) {
        if (!separate() || !token(kind, text)) {
            return false;
        }
        state_ = state::after_value;
        return true;
    }

    bool scalar(std::string_view text) { return scalar(token_kind::string, text); }

    bool bytes(std::span<std::byte const> data) {
        if (!begin_mapping() || !member_name(format::detail::markers::binary) || !put('"') ||
            !sink_.template put_base_encoded<base64>(data) || !put('"')) {
            return false;
        }
        state_ = state::after_value;
        return end_mapping();
    }

private:
    enum class state { start, after_open, after_name, after_value };

    bool name_separator() {
        if (!put(':') || (indent_ != 0 && !put(' '))) {
            return false;
        }
        state_ = state::after_name;
        return true;
    }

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
        return sink_.put_run(std::ranges::begin(text), std::ranges::end(text));
    }

    template <class R>
    bool string(R const& text) {
        if (!put('"')) {
            return false;
        }
        auto run = std::ranges::begin(text);
        auto const last = std::ranges::end(text);
        while (true) {
            auto const escape = find_escape(run, last);
            if (!sink_.put_run(run, escape)) {
                return false;
            }
            if (escape == last) {
                break;
            }
            if constexpr (Escapes == string_escapes::wtf8) {
                run = escape;
                if (!wtf8_escaped(run, last)) {
                    return false;
                }
            } else {
                if (!escaped(*escape)) {
                    return false;
                }
                run = std::ranges::next(escape);
            }
        }
        return put('"');
    }

    // On contiguous input, tests 8 bytes per step. The first flagged byte of a word is exact. A
    // control byte is only a candidate in Native strings, so each candidate is checked.
    template <class I, class S>
    static I find_escape(I first, S last) {
        if constexpr (std::contiguous_iterator<I> && std::sized_sentinel_for<S, I> &&
                      sizeof(std::iter_value_t<I>) == 1 &&
                      std::endian::native == std::endian::little) {
            constexpr std::uint64_t ones = 0x0101010101010101;
            constexpr std::uint64_t highs = 0x8080808080808080;
            auto const zero_bytes = [](std::uint64_t x) { return (x - ones) & ~x & highs; };
            auto const* const begin = std::to_address(first);
            auto const* const end = begin + (last - first);
            auto const* at = begin;
            while (end - at >= 8) {
                std::uint64_t word;
                std::memcpy(&word, at, 8);
                auto flags = ((word - ones * 0x20) & ~word & highs) |
                             zero_bytes(word ^ (ones * '"')) | zero_bytes(word ^ (ones * '\\'));
                if constexpr (Escapes == string_escapes::wtf8) {
                    flags |= zero_bytes(word ^ (ones * 0xED));
                }
                if (flags == 0) {
                    at += 8;
                    continue;
                }
                at += std::countr_zero(flags) / 8;
                if (needs_escape(static_cast<char>(*at))) {
                    return first + (at - begin);
                }
                ++at;
            }
            first += at - begin;
        }
        return std::ranges::find_if(first, last, needs_escape);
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

    static constexpr bool needs_escape(char c) noexcept {
        if constexpr (Escapes == string_escapes::wtf8) {
            auto const byte = static_cast<unsigned char>(c);
            if (byte < 0x20 || byte == 0xED) {
                return true;
            }
        }
        return escape_letter(c) != '\0';
    }

    bool escaped(char c) { return put('\\') && put(escape_letter(c)); }

    template <class I, class S>
    bool wtf8_escaped(I& at, S last) {
        char const c = *at;
        ++at;
        auto const byte = static_cast<unsigned char>(c);
        if (escape_letter(c) != '\0') {
            return escaped(c);
        }
        if (byte < 0x20) {
            return unicode_escape(byte);
        }
        if (at == last || static_cast<unsigned char>(*at) < 0xA0) {
            return put(c);
        }
        auto const second = static_cast<unsigned char>(*at);
        auto const third = static_cast<unsigned char>(*++at);
        ++at;
        return unicode_escape(0xD000u | ((second & 0x3Fu) << 6) | (third & 0x3Fu));
    }

    bool unicode_escape(unsigned unit) {
        constexpr std::string_view digits = "0123456789abcdef";
        return put('\\') && put('u') && put(digits[(unit >> 12) & 0xF]) &&
               put(digits[(unit >> 8) & 0xF]) && put(digits[(unit >> 4) & 0xF]) &&
               put(digits[unit & 0xF]);
    }

    bool put(char c) { return sink_.put(c); }

    Sink& sink_;
    std::size_t indent_;
    std::size_t depth_ = 0;
    state state_ = state::start;
};

} // namespace bq::format::json::detail
