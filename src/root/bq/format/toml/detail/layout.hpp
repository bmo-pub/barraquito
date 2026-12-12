#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/toml/detail/emitter.hpp>

#include <cstddef>
#include <ranges>
#include <string_view>

namespace bq::format::toml::detail {

inline constexpr std::size_t quotes_size = 2;

// The longest run of members at the end of a table that can be sections. Only a trailing run can:
// a key after a section header belongs to that section.
template <class Members, class IsSection>
std::size_t section_run_start(Members const& members, IsSection is_section) {
    auto start = members.size();
    while (start > 0 && is_section(members[start - 1])) {
        --start;
    }
    return start;
}

// A scalar array is one line when a lower bound of its line size fits. `prefix_size` is the size of
// `key = ` before it, or 0. `element_size` gives the bound for one element, or nothing when the
// element cannot be on one line.
template <class Tree, class Emitter, class ElementSize>
bool is_one_line_array(Tree const& array, std::size_t prefix_size, Emitter const& emitter,
                       ElementSize element_size) {
    constexpr std::string_view brackets = "[]";
    if (emitter.options().multiline_arrays && !std::ranges::empty(array.children())) {
        return false;
    }
    std::size_t size = prefix_size + brackets.size();
    bool first = true;
    for (auto const& [key, element] : array.children()) {
        auto const bound = element_size(element);
        if (!bound) {
            return false;
        }
        size += (first ? 0 : emitter.element_separator().size()) + *bound;
        first = false;
    }
    return size <= format::detail::no_limit_if_zero(emitter.options().line_width);
}

} // namespace bq::format::toml::detail
