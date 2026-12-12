#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/ascii_escape.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/json/detail/token_kind.hpp>
#include <bq/format/json/options.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <optional>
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
    emitter(Sink& sink, json::write_options const& options)
        : sink_(sink), indent_(options.indent), text_limit_(options.text_limit),
          ascii_(options.ascii), final_newline_(options.final_newline),
          crlf_(options.line_ending == format::line_ending::crlf),
          flow_width_(options.indent == 0 ? 0 : options.flow_width) {}

    // The smallest flow element with its separator: `"", `.
    static constexpr std::size_t min_flow_element_size = 4;

    // 0 when sequences are never written in flow style.
    std::size_t flow_width() const noexcept { return flow_width_; }

    std::optional<std::size_t> flow_element_size(std::string_view text) const {
        return string_size(text);
    }

    // `["a", "b"]` at the place of one value.
    template <std::ranges::input_range Texts>
    bool flow_sequence(Texts&& texts) {
        if (!separate() || !put('[')) {
            return false;
        }
        bool first = true;
        for (std::string_view const text : texts) {
            if ((!first && !raw(std::string_view(", "))) || !string(text)) {
                return false;
            }
            first = false;
        }
        state_ = state::after_value;
        return put(']');
    }

    // Native: the largest Payload written as text.
    std::size_t text_limit() const noexcept {
        return format::detail::no_limit_if_zero(text_limit_);
    }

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

    // After the root value.
    bool end() { return !final_newline_ || put_line_ending(); }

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
        if (!put_line_ending()) {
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
            run = escape;
            if constexpr (Escapes == string_escapes::wtf8) {
                if (!wtf8_escaped(run, last)) {
                    return false;
                }
            } else if (static_cast<unsigned char>(*run) >= 0x80) {
                if (!code_point_escaped(run, last)) {
                    return false;
                }
            } else {
                if (!escaped(*run)) {
                    return false;
                }
                ++run;
            }
        }
        return put('"');
    }

    std::size_t string_size(std::string_view text) const {
        std::size_t size = 2;
        auto run = text.begin();
        while (true) {
            auto const escape = find_escape(run, text.end());
            size += static_cast<std::size_t>(escape - run);
            if (escape == text.end()) {
                return size;
            }
            run = escape;
            size += escaped_size(run, text.end());
        }
    }

    // The size of the escape at `at`, as `string` writes it; moves `at` past the escaped bytes.
    std::size_t escaped_size(std::string_view::iterator& at,
                             std::string_view::iterator last) const {
        constexpr std::size_t unicode_escape_size = 6;
        auto const byte = static_cast<unsigned char>(*at);
        if (byte >= 0x80) {
            if constexpr (Escapes == string_escapes::wtf8) {
                if (byte == 0xED && last - at >= 2 && static_cast<unsigned char>(at[1]) >= 0xA0) {
                    at += 3;
                    return unicode_escape_size;
                }
                if (!ascii_) {
                    ++at;
                    return 1;
                }
            }
            format::detail::ascii_escape const escape(std::string_view(at, last), 0,
                                                      format::detail::ascii_escape_syntax::utf16_u);
            at += std::max<std::size_t>(escape.text_size(), 1);
            return escape.written().size();
        }
        ++at;
        return escape_letter(static_cast<char>(byte)) != '\0' ? 2 : unicode_escape_size;
    }

    // On contiguous input, tests 8 bytes per step. The first flagged byte of a word is exact. A
    // control byte is only a candidate in Native strings, so each candidate is checked.
    template <class I, class S>
    I find_escape(I first, S last) const {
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
                if (ascii_) {
                    flags |= word & highs;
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
        return std::ranges::find_if(first, last, [this](char c) { return needs_escape(c); });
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

    bool needs_escape(char c) const noexcept {
        auto const byte = static_cast<unsigned char>(c);
        if (ascii_ && byte >= 0x80) {
            return true;
        }
        if constexpr (Escapes == string_escapes::wtf8) {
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
        auto const byte = static_cast<unsigned char>(c);
        if (byte >= 0x80) {
            auto const second = std::ranges::next(at);
            if (byte == 0xED && second != last && static_cast<unsigned char>(*second) >= 0xA0) {
                return lone_surrogate_escaped(at);
            }
            if (ascii_) {
                return code_point_escaped(at, last);
            }
            ++at;
            return put(c);
        }
        ++at;
        if (escape_letter(c) != '\0') {
            return escaped(c);
        }
        return unicode_escape(byte);
    }

    template <class I>
    bool lone_surrogate_escaped(I& at) {
        auto const second = static_cast<unsigned char>(*++at);
        auto const third = static_cast<unsigned char>(*++at);
        ++at;
        return unicode_escape(0xD000u | ((second & 0x3Fu) << 6) | (third & 0x3Fu));
    }

    // Writers give well-formed UTF-8 here, so the sequence always decodes.
    template <class I, class S>
    bool code_point_escaped(I& at, S last) {
        std::array<char, 4> sequence{};
        std::size_t taken = 0;
        for (auto next = at; taken < sequence.size() && next != last; ++taken, ++next) {
            sequence[taken] = *next;
        }
        format::detail::ascii_escape const escape(std::string_view(sequence.data(), taken), 0,
                                                  format::detail::ascii_escape_syntax::utf16_u);
        std::ranges::advance(at, escape.text_size());
        return escape.text_size() != 0 && raw(escape.written());
    }

    bool unicode_escape(unsigned unit) {
        constexpr std::string_view digits = "0123456789abcdef";
        return put('\\') && put('u') && put(digits[(unit >> 12) & 0xF]) &&
               put(digits[(unit >> 8) & 0xF]) && put(digits[(unit >> 4) & 0xF]) &&
               put(digits[unit & 0xF]);
    }

    bool put_line_ending() { return (!crlf_ || put('\r')) && put('\n'); }

    bool put(char c) { return sink_.put(c); }

    Sink& sink_;
    std::size_t indent_;
    std::size_t text_limit_;
    bool ascii_;
    bool final_newline_;
    bool crlf_;
    std::size_t flow_width_;
    std::size_t depth_ = 0;
    state state_ = state::start;
};

} // namespace bq::format::json::detail
