#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/text_check.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>

namespace bq::detail::object_format::interop {

inline constexpr std::string_view prefix = "$bq:";
inline constexpr std::string_view type_key = "$bq:t";
inline constexpr std::string_view anchor_key = "$bq:a";
inline constexpr std::string_view sequence_marker = "$bq:[]";
inline constexpr std::string_view mapping_marker = "$bq:{}";
inline constexpr std::string_view alias_prefix = "$bq:*";
inline constexpr std::string_view merge_key = "$bq:<<";
inline constexpr char anchor_separator = '&';

namespace types {
inline constexpr std::string_view number = "num";
inline constexpr std::string_view integer = "int";
inline constexpr std::string_view floating = "float";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view null = "null";
inline constexpr std::string_view string = "str";
inline constexpr std::string_view bytes = "bin";
inline constexpr std::string_view binary_text = "binary";
} // namespace types

// YAML tag names that the readers and writers treat specially, after tag expansion.
namespace tag_names {
inline constexpr std::string_view binary = "binary";
inline constexpr std::string_view sequence = "seq";
inline constexpr std::string_view mapping = "map";
inline constexpr std::string_view merge_key = "merge";
} // namespace tag_names

// The n of a text of the form $ⁿbq:…, or 0 for any other text.
constexpr std::size_t reserved_dollars(std::string_view text) noexcept {
    auto const dollars = text.find_first_not_of('$');
    if (dollars == 0 || dollars == std::string_view::npos ||
        !text.substr(dollars).starts_with(prefix.substr(1))) {
        return 0;
    }
    return dollars;
}

constexpr bool is_attribute_key(std::string_view key) noexcept {
    return key == type_key || key == anchor_key;
}

using object_format::node_kind;

constexpr char sequence_open = '[';
constexpr char sequence_close = ']';
constexpr char mapping_open = '{';
constexpr char mapping_close = '}';

// The container kind named by the byte after `$bq:`, if any.
constexpr std::optional<node_kind> marker_kind(std::string_view payload) noexcept {
    if (payload.size() <= prefix.size() || !payload.starts_with(prefix)) {
        return std::nullopt;
    }
    switch (payload[prefix.size()]) {
    case sequence_open:
        return node_kind::sequence;
    case mapping_open:
        return node_kind::mapping;
    default:
        return std::nullopt;
    }
}

struct container_marker {
    node_kind kind;
    std::string_view tag;
    std::string_view anchor;

    friend constexpr bool operator==(container_marker const&,
                                     container_marker const&) noexcept = default;
};

// `$bq:[tag]&anchor` or `$bq:{tag}&anchor`: the tag runs to the last closing bracket of the
// kind, then comes nothing or `&` and a non-empty anchor.
constexpr std::optional<container_marker> parse_marker(std::string_view payload) noexcept {
    auto const kind = marker_kind(payload);
    if (!kind) {
        return std::nullopt;
    }
    auto const body = payload.substr(prefix.size() + 1);
    auto const close = body.rfind(*kind == node_kind::sequence ? sequence_close : mapping_close);
    if (close == std::string_view::npos) {
        return std::nullopt;
    }
    auto const rest = body.substr(close + 1);
    if (!rest.empty() && (rest.size() == 1 || rest.front() != anchor_separator)) {
        return std::nullopt;
    }
    return container_marker{*kind, body.substr(0, close), rest.empty() ? rest : rest.substr(1)};
}

// A value Payload or a Key of the form `$bq:*name`; an empty name refers to no anchor.
constexpr bool is_alias(std::string_view text) noexcept {
    return text.starts_with(alias_prefix);
}

// Writes `$bq:[tag]&anchor` or `$bq:{tag}&anchor` into `out`; no `&` when the anchor is empty.
inline void format_marker(std::string& out, node_kind kind, std::string_view tag,
                          std::string_view anchor = {}) {
    bool const sequence = kind == node_kind::sequence;
    out.assign(prefix);
    out += sequence ? sequence_open : mapping_open;
    out += tag;
    out += sequence ? sequence_close : mapping_close;
    if (!anchor.empty()) {
        out += anchor_separator;
        out += anchor;
    }
}

// The name in an alias `$bq:*name` (a value Payload or a Key), or empty.
constexpr std::string_view alias_name(std::string_view text) noexcept {
    return is_alias(text) ? text.substr(alias_prefix.size()) : std::string_view();
}

// Non-empty UTF-8 with no white space, no control characters, no U+FEFF and none of `[]{},`.
constexpr bool is_anchor_name(std::string_view name) noexcept {
    constexpr std::string_view flow_indicators = "[]{},";
    if (name.empty()) {
        return false;
    }
    for (std::size_t at = 0; at < name.size();) {
        auto const c = static_cast<unsigned char>(name[at]);
        if (c < 0x80) {
            if (c <= 0x20 || c == 0x7F || flow_indicators.contains(name[at])) {
                return false;
            }
            ++at;
            continue;
        }
        auto const size = utf8_sequence_size(name, at);
        if (size == 0 || (size == 2 && is_c1_control(name, at)) ||
            name.substr(at, size) == utf8_byte_order_mark) {
            return false;
        }
        at += size;
    }
    return true;
}

// The Payload of the first Child with an attribute Key, or empty.
template <document Tree>
std::string_view attribute(Tree const& tree, std::string_view key) {
    for (auto const& [name, child] : tree.children()) {
        if (std::string_view(name) == key) {
            return payload_text(child.payload());
        }
    }
    return {};
}

} // namespace bq::detail::object_format::interop
