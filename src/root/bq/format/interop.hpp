#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop.hpp>

#include <algorithm>
#include <ranges>
#include <string>
#include <string_view>

// Read-side queries on Interop Documents (`read(input, bq::format::interop)`), so that code does
// not parse the `$bq:` spelling itself. Results view the Tree's own text.
//
// A raw `put` on an Interop Document takes Document spelling, for Payloads and Keys: untrusted
// text must go through `escaped` first, or it can inject markers and aliases (`put("$bq:[]")`
// turns a string into a sequence; `put("$bq:*db_password")` copies that anchor's value).
namespace bq::interop {

using node_kind = bq::detail::object_format::node_kind;

// Classification: Children that are all attribute Keys (`$bq:t`, `$bq:a`) make a scalar, whatever
// the Payload; a leaf is a container only when its Payload is a container marker; any other Tree
// with Children is a mapping unless its Payload is a sequence marker.
template <bq::detail::object_format::document Tree>
node_kind kind(Tree const& tree) {
    namespace names = bq::detail::object_format::interop;
    auto const& children = tree.children();
    auto const all_attributes = std::ranges::all_of(
        children, [](auto const& entry) { return names::is_attribute_key(entry.first); });
    if (!std::ranges::empty(children) && all_attributes) {
        return node_kind::scalar;
    }
    auto const marked = names::marker_kind(bq::detail::object_format::payload_text(tree.payload()));
    if (std::ranges::empty(children)) {
        return marked.value_or(node_kind::scalar);
    }
    return marked.value_or(node_kind::mapping);
}

// The `$bq:t` value of a scalar, or the tag in a container marker; empty when none.
template <bq::detail::object_format::document Tree>
std::string_view tag(Tree const& tree) {
    namespace names = bq::detail::object_format::interop;
    if (kind(tree) == node_kind::scalar) {
        return names::attribute(tree, names::type_key);
    }
    auto const marker =
        names::parse_marker(bq::detail::object_format::payload_text(tree.payload()));
    return marker ? marker->tag : std::string_view();
}

// A Key or string Payload of the form $ⁿbq:… (n ≥ 1) gets one more `$`, as the Interop readers
// store third-party text; any other text is unchanged.
inline std::string escaped(std::string_view text) {
    if (bq::detail::object_format::interop::reserved_dollars(text) == 0) {
        return std::string(text);
    }
    std::string result;
    result.reserve(text.size() + 1);
    result += '$';
    result += text;
    return result;
}

// Removes the one `$` that `escaped` adds (n ≥ 2), as the Interop writers do. Any other text,
// including a single-`$` reserved spelling such as `$bq:[]`, is unchanged.
constexpr std::string_view unescaped(std::string_view text) noexcept {
    return bq::detail::object_format::interop::reserved_dollars(text) >= 2 ? text.substr(1) : text;
}

template <bq::detail::object_format::document Tree>
bool is_null(Tree const& tree) {
    namespace names = bq::detail::object_format::interop;
    return kind(tree) == node_kind::scalar &&
           names::attribute(tree, names::type_key) == names::types::null;
}

} // namespace bq::interop
