#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <optional>
#include <ranges>
#include <string_view>

// ADR 0029. Type and tag names belong to each Format.
namespace bq::format::detail::interop {

using bq::format::annotation::node_kind;

inline constexpr std::string_view prefix = "$bq:";

constexpr std::size_t reserved_dollars(std::string_view text) noexcept {
    auto const dollars = text.find_first_not_of('$');
    if (dollars == 0 || dollars == std::string_view::npos ||
        !text.substr(dollars).starts_with(prefix.substr(1))) {
        return 0;
    }
    return dollars;
}

constexpr std::string_view unescaped(std::string_view text) noexcept {
    return reserved_dollars(text) >= 2 ? text.substr(1) : text;
}

enum class attribute_kind { type, anchor, extension };

inline constexpr std::string_view type_key = "$bq:t";
inline constexpr std::string_view anchor_key = "$bq:a";
inline constexpr std::string_view extension_key = "$bq:x";

constexpr std::optional<attribute_kind> attribute_of(std::string_view key) noexcept {
    if (key == type_key) {
        return attribute_kind::type;
    }
    if (key == anchor_key) {
        return attribute_kind::anchor;
    }
    if (key == extension_key) {
        return attribute_kind::extension;
    }
    return std::nullopt;
}

constexpr bool may_repeat(attribute_kind kind) noexcept {
    return kind == attribute_kind::extension;
}

template <source_document Tree>
std::string_view attribute(Tree const& tree, std::string_view key) {
    for (auto const& [name, child] : tree.children()) {
        if (std::string_view(name) == key) {
            return payload_text(child.payload());
        }
    }
    return {};
}

inline constexpr std::string_view sequence_descriptor = "$bq:[]";
inline constexpr std::string_view mapping_descriptor = "$bq:{}";
inline constexpr char sequence_open = '[';
inline constexpr char sequence_close = ']';
inline constexpr char mapping_open = '{';
inline constexpr char mapping_close = '}';
inline constexpr char anchor_separator = '&';

constexpr std::optional<node_kind> descriptor_kind(std::string_view payload) noexcept {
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

enum class children_shape { none, attributes_only, other };

// ADR 0029.
constexpr node_kind kind_of(std::string_view payload, children_shape children) noexcept {
    if (children == children_shape::attributes_only) {
        return node_kind::scalar;
    }
    return descriptor_kind(payload).value_or(children == children_shape::none ? node_kind::scalar
                                                                              : node_kind::mapping);
}

template <source_document Tree>
struct annotation_info {
    node_kind kind;
    Tree const* type = nullptr;
    Tree const* anchor = nullptr;
    Tree const* first_extension = nullptr;
    Tree const* rejected = nullptr;
};

// `rejects(kind, position, child)`: `position` counts the earlier `$bq:x` Children.
template <source_document Tree, class Rejects>
annotation_info<Tree> scan_annotations(Tree const& tree, Rejects const& rejects) {
    auto const& children = tree.children();
    auto const payload = payload_text(tree.payload());
    auto entry = std::ranges::begin(children);
    auto const last = std::ranges::end(children);
    if (entry == last) {
        return {.kind = kind_of(payload, children_shape::none)};
    }
    if (std::ranges::next(entry) == last && std::string_view(entry->first) == type_key) {
        auto const* type = &entry->second;
        return {.kind = node_kind::scalar,
                .type = type,
                .rejected = std::ranges::empty(type->children()) ? nullptr : type};
    }
    annotation_info<Tree> info{.kind = node_kind::scalar};
    std::size_t extensions = 0;
    for (; entry != last; ++entry) {
        auto const attribute = attribute_of(std::string_view(entry->first));
        if (!attribute) {
            return {.kind = kind_of(payload, children_shape::other)};
        }
        auto const* child = &entry->second;
        bool repeated = false;
        std::size_t position = 0;
        if (*attribute == attribute_kind::extension) {
            if (info.first_extension == nullptr) {
                info.first_extension = child;
            }
            position = extensions++;
        } else {
            auto& slot = *attribute == attribute_kind::type ? info.type : info.anchor;
            repeated = slot != nullptr;
            if (!repeated) {
                slot = child;
            }
        }
        if (info.rejected == nullptr && (repeated || !std::ranges::empty(child->children()) ||
                                         rejects(*attribute, position, *child))) {
            info.rejected = child;
        }
    }
    return info;
}

template <source_document Tree>
bool valid_attribute(Tree const& attribute) {
    auto const value = payload_text(attribute.payload());
    return std::ranges::empty(attribute.children()) && !value.empty() && is_text(value);
}

struct descriptor {
    node_kind kind;
    std::string_view qualifier;
    std::string_view anchor;

    friend constexpr bool operator==(descriptor const&, descriptor const&) noexcept = default;
};

// ADR 0029: the qualifier runs to the last closing bracket of its kind.
constexpr std::optional<descriptor> parse_descriptor(std::string_view payload) noexcept {
    auto const kind = descriptor_kind(payload);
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
    return descriptor{*kind, body.substr(0, close), rest.empty() ? rest : rest.substr(1)};
}

// ADR 0029: the type runs to the first `)`.
inline constexpr char type_open = '(';
inline constexpr char type_close = ')';

struct typed_value {
    std::string_view type;
    std::string_view payload;

    friend constexpr bool operator==(typed_value const&, typed_value const&) noexcept = default;
};

constexpr std::optional<typed_value> parse_typed_value(std::string_view key) noexcept {
    if (key.size() <= prefix.size() || !key.starts_with(prefix) ||
        key[prefix.size()] != type_open) {
        return std::nullopt;
    }
    auto const body = key.substr(prefix.size() + 1);
    auto const close = body.find(type_close);
    if (close == std::string_view::npos) {
        return std::nullopt;
    }
    return typed_value{body.substr(0, close), body.substr(close + 1)};
}

inline constexpr std::string_view alias_prefix = "$bq:*";

constexpr bool is_alias(std::string_view text) noexcept {
    return text.starts_with(alias_prefix);
}

constexpr std::string_view alias_name(std::string_view text) noexcept {
    return is_alias(text) ? text.substr(alias_prefix.size()) : std::string_view();
}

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

} // namespace bq::format::detail::interop
