#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>

#include <algorithm>
#include <ranges>
#include <string>
#include <string_view>

// Untrusted text needs `escaped` before a raw `put`.
namespace bq::format::annotation {

template <bq::format::detail::source_document Tree>
node_kind kind(Tree const& tree) {
    namespace interop = bq::format::detail::interop;
    auto const& children = tree.children();
    auto shape = interop::children_shape::none;
    if (!std::ranges::empty(children)) {
        shape = std::ranges::all_of(children,
                                    [](auto const& entry) {
                                        return interop::attribute_of(entry.first).has_value();
                                    })
                    ? interop::children_shape::attributes_only
                    : interop::children_shape::other;
    }
    return interop::kind_of(bq::format::detail::payload_text(tree.payload()), shape);
}

template <bq::format::detail::source_document Tree>
std::string_view qualifier(Tree const& tree) {
    namespace interop = bq::format::detail::interop;
    if (kind(tree) == node_kind::scalar) {
        return interop::attribute(tree, interop::type_key);
    }
    auto const descriptor =
        interop::parse_descriptor(bq::format::detail::payload_text(tree.payload()));
    return descriptor ? descriptor->qualifier : std::string_view();
}

inline std::string escaped(std::string_view text) {
    std::string buffer;
    return std::string(bq::format::detail::interop::escaped(text, buffer));
}

constexpr std::string_view unescaped(std::string_view text) noexcept {
    return bq::format::detail::interop::unescaped(text);
}

} // namespace bq::format::annotation

namespace bq {
namespace annotation = bq::format::annotation;
} // namespace bq
