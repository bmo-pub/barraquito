#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/ascii_escape.hpp>
#include <bq/format/line_ending.hpp>
#include <bq/format/xml/options.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace bq::format::xml::detail {

constexpr std::string_view text_escape(char c) noexcept {
    switch (c) {
    case '&':
        return "&amp;";
    case '<':
        return "&lt;";
    case '>':
        return "&gt;";
    case '\r':
        return "&#xD;";
    default:
        return {};
    }
}

// For values in `"`.
constexpr std::string_view attribute_escape(char c) noexcept {
    switch (c) {
    case '&':
        return "&amp;";
    case '<':
        return "&lt;";
    case '"':
        return "&quot;";
    case '\t':
        return "&#x9;";
    case '\n':
        return "&#xA;";
    case '\r':
        return "&#xD;";
    default:
        return {};
    }
}

// Puts `text` as runs of unescaped characters and replacements; stops when `put` returns false.
template <class Escape, class Put>
constexpr bool put_escaped(std::string_view text, Escape escape, Put put) {
    std::size_t run = 0;
    for (std::size_t at = 0; at < text.size(); ++at) {
        auto const replacement = escape(text[at]);
        if (replacement.empty()) {
            continue;
        }
        if (!put(text.substr(run, at - run)) || !put(replacement)) {
            return false;
        }
        run = at + 1;
    }
    return put(text.substr(run));
}

// Every call returns false when the sink is full.
template <class Sink>
class emitter {
public:
    emitter(Sink& sink, bq::format::xml::write_options const& options) noexcept
        : sink_(sink), indent_(options.indent),
          base64_line_bytes_(options.base64_line_width / 4 * 3),
          line_ending_(options.line_ending == format::line_ending::crlf ? "\r\n" : "\n"),
          ascii_(options.ascii) {}

    bool indents() const noexcept { return indent_ > 0; }

    // A line end and the indentation of `depth`, except before the first markup.
    bool line(std::size_t depth) {
        if (indent_ == 0 || empty_) {
            return true;
        }
        if (!line_end()) {
            return false;
        }
        for (std::size_t i = 0; i < indent_ * depth; ++i) {
            if (!sink_.put(' ')) {
                return false;
            }
        }
        return true;
    }

    bool line_end() { return put(line_ending_); }

    bool start_tag(std::string_view name) { return put("<") && put(name); }

    bool attribute(std::string_view name, std::string_view value) {
        return put(" ") && put(name) && put("=\"") && escaped(value, attribute_escape) && put("\"");
    }

    bool raw_attribute(std::string_view name, std::string_view value, char quote) {
        std::string_view const q(&quote, 1);
        return put(" ") && put(name) && put("=") && put(q) && put(value) && put(q);
    }

    bool base64_attribute(std::string_view name, std::span<std::byte const> bytes) {
        return put(" ") && put(name) && put("=\"") && padded_base64(bytes) && put("\"");
    }

    // Standard base64 with padding; with `layout`, on lines one level deeper than `depth`.
    bool base64(std::span<std::byte const> bytes, std::size_t depth, bool layout) {
        if (!layout || bytes.empty()) {
            return padded_base64(bytes);
        }
        while (!bytes.empty()) {
            auto const chunk =
                bytes.first(base64_line_bytes_ == 0 ? bytes.size()
                                                    : std::min(bytes.size(), base64_line_bytes_));
            if (!line(depth + 1) || !padded_base64(chunk)) {
                return false;
            }
            bytes = bytes.subspan(chunk.size());
        }
        return line(depth);
    }

    bool end_start_tag() { return put(">"); }

    bool end_empty_element() { return put("/>"); }

    bool end_tag(std::string_view name) { return put("</") && put(name) && put(">"); }

    bool text(std::string_view text) { return escaped(text, text_escape); }

    bool put(std::string_view text) {
        empty_ = empty_ && text.empty();
        return sink_.put_run(text.begin(), text.end());
    }

private:
    bool padded_base64(std::span<std::byte const> bytes) {
        auto const whole = bytes.size() / 3 * 3;
        if (!sink_.template put_base_encoded<bq::base64>(bytes.first(whole))) {
            return false;
        }
        auto const tail = bytes.subspan(whole);
        if (tail.empty()) {
            return true;
        }
        std::array<char, 4> group{};
        (void)bq::base_encode<bq::base64>(tail, group, {.pad = true});
        return put(std::string_view(group.data(), group.size()));
    }

    template <class Escape>
    bool escaped(std::string_view text, Escape escape) {
        if (!ascii_) {
            return put_escaped(text, escape, [this](std::string_view run) { return put(run); });
        }
        std::size_t run = 0;
        for (std::size_t at = 0; at < text.size();) {
            auto const character = format::detail::ascii_escape(
                text, at, format::detail::ascii_escape_syntax::xml_hex_reference);
            auto const size = std::max<std::size_t>(character.text_size(), 1);
            auto const replacement =
                character.written().empty() ? escape(text[at]) : character.written();
            if (!replacement.empty()) {
                if (!put(text.substr(run, at - run)) || !put(replacement)) {
                    return false;
                }
                run = at + size;
            }
            at += size;
        }
        return put(text.substr(run));
    }

    Sink& sink_;
    std::size_t indent_;
    std::size_t base64_line_bytes_;
    std::string_view line_ending_;
    bool ascii_;
    bool empty_ = true;
};

} // namespace bq::format::xml::detail
