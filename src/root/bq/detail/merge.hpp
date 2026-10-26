#pragma once

#include <bq/detail/children.hpp>
#include <bq/merge_error.hpp>

#include <concepts>
#include <cstddef>
#include <iterator>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail {

template <class Tree, class Source>
concept mergeable_from =
    std::same_as<std::remove_cvref_t<Source>, Tree> &&
    std::assignable_from<typename Tree::payload_type&,
                         decltype(std::forward_like<Source>(
                             std::declval<typename Tree::payload_type&>()))> &&
    std::constructible_from<Tree, Source> && map_like<typename Tree::children_type> &&
    equal_range_lookup<typename Tree::children_type, typename Tree::children_type::key_type> &&
    equal_range_lookup<typename Tree::children_type const,
                       typename Tree::children_type::key_type> &&
    insertable<typename Tree::children_type, typename Tree::children_type::key_type,
               children_end::back>;

template <class Tree, class Source>
constexpr void merge_into(Tree& destination, Source&& source, std::size_t depth) {
    destination.payload() = std::forward_like<Source>(source.payload());
    auto& children = destination.children();
    auto& source_children = source.children();
    for (auto& entry : source_children) {
        auto const& key = entry.first;
        if constexpr (!unique_keys<typename Tree::children_type>) {
            auto const [first, last] = source_children.equal_range(key);
            if (std::next(first) != last) {
                throw merge_error(depth, merge_errc::repeated_source_key);
            }
        }
        auto const [match, last] = children.equal_range(key);
        if (match == last) {
            insert_entry<children_end::back>(children, key,
                                             std::forward_like<Source>(entry.second));
        } else if (std::next(match) != last) {
            throw merge_error(depth, merge_errc::ambiguous_destination);
        } else {
            merge_into((*match).second, std::forward_like<Source>(entry.second), depth + 1);
        }
    }
}

} // namespace detail

} // namespace bq
