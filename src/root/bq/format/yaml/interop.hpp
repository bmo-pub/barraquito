#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/interop.hpp>

#include <ranges>
#include <string_view>

namespace bq::yaml {

template <bq::detail::format::document Tree>
std::string_view anchor(Tree const& tree) {
    namespace names = bq::detail::format::interop;
    if (bq::interop::kind(tree) == bq::interop::node_kind::scalar) {
        return names::attribute(tree, names::anchor_key);
    }
    auto const descriptor =
        names::parse_descriptor(bq::detail::format::payload_text(tree.payload()));
    return descriptor ? descriptor->anchor : std::string_view();
}

// `$bq:*` has an empty name: it refers to no anchor, and Dereferencing gives `unknown_anchor`.
constexpr std::string_view alias(std::string_view key) noexcept {
    return bq::detail::format::interop::alias_name(key);
}

template <bq::detail::format::document Tree>
std::string_view alias(Tree const& tree) {
    if (!std::ranges::empty(tree.children())) {
        return {};
    }
    return alias(bq::detail::format::payload_text(tree.payload()));
}

} // namespace bq::yaml
