#pragma once

#include <bq/format/detail/document.hpp>

#include <cstddef>
#include <ranges>
#include <span>
#include <string_view>

namespace bq::format::xml::detail {

template <class Tree>
Tree& add_child(Tree& parent, std::string_view key) {
    return parent.children().emplace_back(key).second;
}

template <class Tree>
void assign(Tree& tree, std::span<std::byte const> bytes) {
    tree.payload().assign_range(bytes);
}

template <class Tree>
void assign(Tree& tree, std::string_view text) {
    assign(tree, std::as_bytes(std::span(text)));
}

template <class Tree>
bool is_leaf(Tree const& tree) noexcept {
    return std::ranges::empty(tree.children());
}

template <class Tree>
std::string_view payload_of(Tree const& tree) noexcept {
    return format::detail::payload_text(tree.payload());
}

} // namespace bq::format::xml::detail
