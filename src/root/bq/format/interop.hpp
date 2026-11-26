#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>

#include <algorithm>
#include <ranges>
#include <string>
#include <string_view>

// Untrusted text needs `escaped` before a raw `put`, or it can inject Container Descriptors and
// Aliases (`put("$bq:*db_password")` copies that anchor's value).
namespace bq::interop {

template <bq::detail::format::document Tree>
node_kind kind(Tree const& tree) {
    namespace annotation = bq::detail::format::interop;
    auto const& children = tree.children();
    auto const all_attributes = std::ranges::all_of(children, [](auto const& entry) {
        return annotation::attribute_of(entry.first).has_value();
    });
    if (!std::ranges::empty(children) && all_attributes) {
        return node_kind::scalar;
    }
    auto const described =
        annotation::descriptor_kind(bq::detail::format::payload_text(tree.payload()));
    if (std::ranges::empty(children)) {
        return described.value_or(node_kind::scalar);
    }
    return described.value_or(node_kind::mapping);
}

template <bq::detail::format::document Tree>
std::string_view qualifier(Tree const& tree) {
    namespace annotation = bq::detail::format::interop;
    if (kind(tree) == node_kind::scalar) {
        return annotation::attribute(tree, annotation::type_key);
    }
    auto const descriptor =
        annotation::parse_descriptor(bq::detail::format::payload_text(tree.payload()));
    return descriptor ? descriptor->qualifier : std::string_view();
}

inline std::string escaped(std::string_view text) {
    std::string buffer;
    return std::string(bq::detail::format::interop::escaped(text, buffer));
}

constexpr std::string_view unescaped(std::string_view text) noexcept {
    return bq::detail::format::interop::unescaped(text);
}

} // namespace bq::interop
