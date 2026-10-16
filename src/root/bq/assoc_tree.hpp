#pragma once

#include <bq/detail/config.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <memory_resource>
#include <utility>

namespace bq {

namespace detail {

template <class Key, class Hash, class KeyEqual, class Allocator, std::size_t IndexThreshold>
struct assoc_binder {
    template <class Tree>
    using type = ordered_multimap<
        Key, Tree, Hash, KeyEqual,
        typename std::allocator_traits<Allocator>::template rebind_alloc<std::pair<Key const, Tree>>,
        IndexThreshold>;
};

} // namespace detail

template <class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          class Allocator = std::allocator<void>, std::size_t IndexThreshold = 16>
using assoc_tree =
    tree<Payload,
         detail::assoc_binder<Key, Hash, KeyEqual, Allocator, IndexThreshold>::template type>;

template <class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          class Allocator = std::allocator<void>, std::size_t IndexThreshold = 16>
using assoc_forest =
    typename assoc_tree<Key, Payload, Hash, KeyEqual, Allocator, IndexThreshold>::children_type;

namespace pmr {

template <class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          std::size_t IndexThreshold = 16>
using assoc_tree =
    bq::assoc_tree<Key, Payload, Hash, KeyEqual, std::pmr::polymorphic_allocator<>, IndexThreshold>;

template <class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          std::size_t IndexThreshold = 16>
using assoc_forest =
    bq::assoc_forest<Key, Payload, Hash, KeyEqual, std::pmr::polymorphic_allocator<>, IndexThreshold>;

} // namespace pmr

} // namespace bq
