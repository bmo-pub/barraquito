#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>

#include <ranges>
#include <string_view>

namespace bq::format::yaml {

template <bq::format::detail::source_document Tree>
std::string_view anchor(Tree const& tree) {
    namespace names = bq::format::detail::interop;
    if (bq::format::annotation::kind(tree) == bq::format::annotation::node_kind::scalar) {
        return names::attribute(tree, names::anchor_key);
    }
    auto const descriptor =
        names::parse_descriptor(bq::format::detail::payload_text(tree.payload()));
    return descriptor ? descriptor->anchor : std::string_view();
}

// `$bq:*` has an empty name: it refers to no anchor, and Dereferencing gives `unknown_anchor`.
constexpr std::string_view alias(std::string_view key) noexcept {
    return bq::format::detail::interop::alias_name(key);
}

template <bq::format::detail::source_document Tree>
std::string_view alias(Tree const& tree) {
    if (!std::ranges::empty(tree.children())) {
        return {};
    }
    return alias(bq::format::detail::payload_text(tree.payload()));
}

} // namespace bq::format::yaml
