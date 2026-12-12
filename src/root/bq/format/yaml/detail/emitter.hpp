#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/ascii_escape.hpp>
#include <bq/format/detail/base64_lines.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/yaml/detail/scalar_style.hpp>
#include <bq/format/yaml/options.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq::format::yaml::detail {

inline constexpr std::size_t literal_block_limit = 16 * 1024;

constexpr bool valid(yaml::write_options const& options) noexcept {
    return options.indent != 0 && format::detail::is_base64_line_width(options.base64_line_width) &&
           (options.line_width == 0 ||
            options.line_width >= format::detail::max_u_escaped_character_size(options.ascii));
}

// Block style. A container is opened when its first entry arrives, so an empty one is written
// as {} or [] in the place of a scalar.
template <class Sink>
class emitter {
public:
    emitter(Sink& sink, yaml::write_options const& options) : sink_(sink), options_(options) {}

    // Native: the largest Payload written as text.
    std::size_t text_limit() const noexcept {
        return format::detail::no_limit_if_zero(options_.text_limit);
    }

    // The smallest flow element with its separator: `a, `.
    static constexpr std::size_t min_flow_element_size = 3;

    // 0 when sequences are never written in flow style.
    std::size_t flow_width() const noexcept { return options_.flow_width; }

    // Only plain scalars are flow elements, so no element holds a flow indicator.
    std::optional<std::size_t> flow_element_size(std::string_view text) const noexcept {
        return is_plain(text, plain()) ? std::optional(text.size()) : std::nullopt;
    }

    // `[a, b]` at the place of one scalar.
    template <std::ranges::input_range Texts>
    bool flow_sequence(Texts&& texts) {
        if (!begin_value() || !value_separator() || !put('[')) {
            return false;
        }
        bool first = true;
        for (std::string_view const text : texts) {
            if ((!first && !run(", ")) || !run(text)) {
                return false;
            }
            first = false;
        }
        return put(']') && end_line();
    }

    bool begin_mapping(std::string_view tag = {}, std::string_view anchor = {}) {
        return begin_container(true, tag, anchor);
    }
    bool begin_sequence(std::string_view tag = {}, std::string_view anchor = {}) {
        return begin_container(false, tag, anchor);
    }

    // The anchor of the next scalar.
    void anchor(std::string_view name) noexcept { anchor_ = name; }

    bool alias(std::string_view name) {
        return begin_value() && value_separator() && put('*') && run(name) && end_line();
    }

    // `*name :` with a space, because `:` is valid in anchor names.
    bool alias_key(std::string_view name) {
        if (!begin_entry() || !put('*') || !run(name) || !run(std::string_view(" :"))) {
            return false;
        }
        position_ = position::after_key;
        return true;
    }

    bool merge_key() {
        if (!begin_entry() || !run(std::string_view("<<:"))) {
            return false;
        }
        position_ = position::after_key;
        return true;
    }
    bool end_mapping() { return end_container("{}"); }
    bool end_sequence() { return end_container("[]"); }

    template <std::ranges::forward_range R>
    bool member_name(R&& name) {
        if constexpr (std::is_convertible_v<R, std::string_view>) {
            return key(std::string_view(name));
        } else {
            key_.assign(std::ranges::begin(name), std::ranges::end(name));
            return key(key_);
        }
    }

    bool binary_name(std::span<std::byte const> data) {
        constexpr auto prefix = format::detail::markers::binary_key;
        key_.assign(prefix);
        key_.resize(prefix.size() + base_encoded_size<base64>(data.size()));
        (void)base_encode<base64>(data, std::span(key_).subspan(prefix.size()));
        return key(key_);
    }

    // `? !!binary …` with `:` on the next line.
    bool binary_key(std::span<std::byte const> data) {
        if (!begin_entry() || !run(std::string_view("? !!binary ")) ||
            !sink_.template put_base_encoded<base64>(data) || !end_line() ||
            !spaces(frames_.back().indent) || !put(':')) {
            return false;
        }
        position_ = position::after_key;
        return true;
    }

    template <std::ranges::forward_range R>
    bool scalar(R&& text) {
        std::string_view const value(text);
        return text_scalar({}, value, is_plain(value, plain()));
    }

    // A token that the Core schema reads as the type it stands for.
    bool plain_scalar(std::string_view token) { return text_scalar({}, token, true); }

    // `!!type text` for a name without `!`, else `type text`.
    bool tagged_scalar(std::string_view type, std::string_view text) {
        return text_scalar(type, text, is_plain_when_tagged(text, plain()));
    }

    // A tag and text written by the string rules.
    bool tagged_string(std::string_view type, std::string_view text) {
        return text_scalar(type, text, is_plain(text, plain()));
    }

    // Nothing after `key:` or `-`; at the root, where no text is an empty stream, `!!null ""`.
    bool empty_null() {
        if (frames_.empty()) {
            return tagged_scalar("null", {});
        }
        if (anchor_.empty()) {
            return begin_value(dash::bare) && end_line();
        }
        return begin_value() && value_separator() && anchor_property() && end_line();
    }

    bool bytes(std::span<std::byte const> data) {
        if (!begin_value()) {
            return false;
        }
        auto const indent = scalar_indent();
        if (!value_separator() || !anchor_then_space() || !run(std::string_view("!!binary"))) {
            return false;
        }
        auto const line_bytes = options_.base64_line_width / 4 * 3;
        if (line_bytes == 0 || data.size() <= line_bytes) {
            return put(' ') && sink_.template put_base_encoded<base64>(data) && end_line();
        }
        if (!run(std::string_view(" |")) || !end_line()) {
            return false;
        }
        for (std::size_t offset = 0; offset < data.size(); offset += line_bytes) {
            auto const line = data.subspan(offset, std::min(line_bytes, data.size() - offset));
            if (!spaces(indent) || !sink_.template put_base_encoded<base64>(line) || !end_line()) {
                return false;
            }
        }
        return true;
    }

private:
    enum class position { line_start, after_key, after_dash };

    struct frame {
        bool is_mapping;
        std::size_t indent;
        bool tagged;
        bool has_entries = false;
    };

    // An anchor and a tag are written at once; the entries start on the next line.
    bool begin_container(bool is_mapping, std::string_view tag, std::string_view anchor) {
        if (!begin_value(dash::padded)) {
            return false;
        }
        auto const indent =
            !is_mapping && options_.indentless_sequences && position_ == position::after_key
                ? frames_.back().indent
                : value_indent();
        frames_.push_back({is_mapping, indent, !tag.empty() || !anchor.empty()});
        if (tag.empty() && anchor.empty()) {
            return true;
        }
        anchor_ = anchor;
        return value_separator() &&
               (tag.empty() ? anchor_property() : anchor_then_space() && tag_name(tag));
    }

    bool end_container(std::string_view empty_form) {
        auto const closed = frames_.back();
        frames_.pop_back();
        if (closed.has_entries) {
            return true;
        }
        if (closed.tagged) {
            return put(' ') && run(empty_form) && end_line();
        }
        return value_separator() && run(empty_form) && end_line();
    }

    std::size_t value_indent() const {
        switch (position_) {
        case position::after_key:
            return frames_.back().indent + options_.indent;
        case position::after_dash:
            return dash_column_ + dash_step();
        default:
            return frames_.empty() ? 0 : frames_.back().indent;
        }
    }

    // Continuation lines of a scalar at the root are indented too, so that they never look like a
    // document marker.
    std::size_t scalar_indent() const { return frames_.empty() ? options_.indent : value_indent(); }

    // `-   a: 1` with an indent of 4: the dash is padded to the next level.
    std::size_t dash_step() const { return std::max<std::size_t>(options_.indent, 2); }

    // The first entry of a container opened after a Key starts on the next line; after a dash it
    // stays on the dash's line.
    bool begin_entry() {
        auto& top = frames_.back();
        if (!top.has_entries) {
            top.has_entries = true;
            if ((top.tagged || position_ == position::after_key) && !end_line()) {
                return false;
            }
        }
        return position_ != position::line_start || spaces(top.indent);
    }

    bool text_scalar(std::string_view type, std::string_view value, bool plain) {
        if (!begin_value()) {
            return false;
        }
        auto const indent = scalar_indent();
        if (!value_separator() || !anchor_then_space() || !tag(type)) {
            return false;
        }
        if (plain) {
            return run(value) && end_line();
        }
        if (value.size() <= literal_block_limit) {
            if (auto const chomping = literal_style(value, options_.ascii);
                chomping != literal_chomping::none) {
                return literal(value, chomping, indent);
            }
        }
        return wrapped_quoted(value, indent) && end_line();
    }

    bool anchor_property() {
        if (anchor_.empty()) {
            return true;
        }
        auto const name = std::exchange(anchor_, {});
        return put('&') && run(name);
    }

    bool anchor_then_space() { return anchor_.empty() || (anchor_property() && put(' ')); }

    bool tag(std::string_view type) { return type.empty() || (tag_name(type) && put(' ')); }

    bool tag_name(std::string_view type) {
        return (type.starts_with('!') || run(std::string_view("!!"))) && run(type);
    }

    enum class dash { bare, spaced, padded };

    bool begin_value(dash form = dash::spaced) {
        if (frames_.empty() || frames_.back().is_mapping) {
            return true;
        }
        auto const space_count = form == dash::bare     ? 0
                                 : form == dash::spaced ? 1
                                                        : dash_step() - 1;
        if (!begin_entry() || !put('-') || !spaces(space_count)) {
            return false;
        }
        dash_column_ = frames_.back().indent;
        position_ = position::after_dash;
        return true;
    }

    bool value_separator() { return position_ != position::after_key || put(' '); }

    bool key(std::string_view text) {
        if (!begin_entry()) {
            return false;
        }
        if (is_plain(text, plain()) && text.size() <= max_implicit_key_size) {
            if (!run(text)) {
                return false;
            }
        } else if (quoted_size(text, options_.ascii) > max_implicit_key_size) {
            if (!run(std::string_view("? ")) || !quoted(text) || !end_line() ||
                !spaces(frames_.back().indent)) {
                return false;
            }
        } else if (!quoted(text)) {
            return false;
        }
        if (!put(':')) {
            return false;
        }
        position_ = position::after_key;
        return true;
    }

    bool literal(std::string_view text, literal_chomping chomping, std::size_t indent) {
        if (!put('|') || (chomping == literal_chomping::strip && !put('-')) || !end_line()) {
            return false;
        }
        if (chomping == literal_chomping::clip) {
            text.remove_suffix(1);
        }
        for (auto const line : std::views::split(text, '\n')) {
            std::string_view const content(line.begin(), line.end());
            if (!content.empty() && (!spaces(indent) || !run(content))) {
                return false;
            }
            if (!end_line()) {
                return false;
            }
        }
        return true;
    }

    bool quoted(std::string_view text) { return put('"') && quoted_content(text) && put('"'); }

    bool quoted_content(std::string_view text) {
        auto run_start = std::size_t{0};
        for (std::size_t at = 0; at < text.size();) {
            auto const character = quoted_character_at(text, at, options_.ascii);
            if (!character.escape().empty()) {
                if (!run(text.substr(run_start, at - run_start)) || !run(character.escape())) {
                    return false;
                }
                run_start = at + character.text_size;
            }
            at += character.text_size;
        }
        return run(text.substr(run_start));
    }

    // Lines of at most line_width bytes, joined by escaped line breaks. A line never splits an
    // escape, and the next line never starts with a space, which YAML would drop.
    bool wrapped_quoted(std::string_view text, std::size_t indent) {
        if (!put('"')) {
            return false;
        }
        if (options_.line_width == 0) {
            return quoted_content(text) && put('"');
        }
        while (true) {
            std::size_t line_size = 0;
            std::size_t end = 0;
            while (end < text.size()) {
                auto const character = quoted_character_at(text, end, options_.ascii);
                if (line_size + character.written_size() > options_.line_width) {
                    break;
                }
                line_size += character.written_size();
                end += character.text_size;
            }
            if (end == text.size()) {
                return quoted_content(text) && put('"');
            }
            auto const line_end = break_before_non_space(text, end);
            if (line_end == text.size()) {
                return quoted_content(text) && put('"');
            }
            if (!quoted_content(text.substr(0, line_end)) || !put('\\') || !end_line() ||
                !spaces(indent)) {
                return false;
            }
            text.remove_prefix(line_end);
        }
    }

    static std::size_t break_before_non_space(std::string_view text, std::size_t end) {
        auto at = end;
        while (at > 0 && text[at] == ' ') {
            do {
                --at;
            } while (at > 0 && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80);
        }
        if (at > 0) {
            return at;
        }
        at = end;
        while (at < text.size() && text[at] == ' ') {
            ++at;
        }
        return at;
    }

    bool end_line() {
        position_ = position::line_start;
        return (options_.line_ending == format::line_ending::lf || put('\r')) && put('\n');
    }

    bool spaces(std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            if (!put(' ')) {
                return false;
            }
        }
        return true;
    }

    plain_rules plain() const noexcept {
        return {options_.max_plain_size, options_.plain_yaml11_words};
    }

    bool run(std::string_view text) { return sink_.put_run(text.begin(), text.end()); }

    bool put(char c) { return sink_.put(c); }

    Sink& sink_;
    yaml::write_options options_;
    std::vector<frame> frames_;
    position position_ = position::line_start;
    std::size_t dash_column_ = 0;
    std::string key_;
    std::string_view anchor_;
};

} // namespace bq::format::yaml::detail
