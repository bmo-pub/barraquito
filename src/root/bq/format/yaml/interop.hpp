#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop.hpp>
#include <bq/format/interop.hpp>

#include <ranges>
#include <string_view>

// YAML reference queries on Interop Documents. The results view the Tree's own text.
namespace bq::yaml {

// The anchor of a scalar (`$bq:a`) or a container (the marker suffix `&name`); empty when none.
template <bq::detail::object_format::document Tree>
std::string_view anchor(Tree const& tree) {
    namespace names = bq::detail::object_format::interop;
    if (bq::interop::kind(tree) == bq::interop::node_kind::scalar) {
        return names::attribute(tree, names::anchor_key);
    }
    auto const marker =
        names::parse_marker(bq::detail::object_format::payload_text(tree.payload()));
    return marker ? marker->anchor : std::string_view();
}

// The anchor name of a Key alias `$bq:*name`; empty when the Key is not an alias. The name of
// `$bq:*` is empty too: it refers to no anchor, and Dereferencing gives `unknown_anchor`.
constexpr std::string_view alias(std::string_view key) noexcept {
    return bq::detail::object_format::interop::alias_name(key);
}

// The anchor name of a value alias, the leaf `$bq:*name`; empty when the Tree is not an alias.
template <bq::detail::object_format::document Tree>
std::string_view alias(Tree const& tree) {
    if (!std::ranges::empty(tree.children())) {
        return {};
    }
    return alias(bq::detail::object_format::payload_text(tree.payload()));
}

} // namespace bq::yaml
