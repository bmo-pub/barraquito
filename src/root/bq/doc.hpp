#pragma once

#include <bq/allocator.hpp>
#include <bq/detail/config.hpp>
#include <bq/flexarray.hpp>
#include <bq/flexarray_codec.hpp>
#include <bq/make_tree.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include <cstddef>
#include <functional>
#include <initializer_list>
#include <memory>
#include <memory_resource>
#include <string>
#include <string_view>
#include <utility>

namespace bq {

namespace detail {

template <class Key, class Hash, class KeyEqual, class Allocator, std::size_t IndexThreshold>
struct assoc_binder {
    template <class Tree>
    using type = ordered_multimap<Key, Tree, Hash, KeyEqual,
                                  typename std::allocator_traits<Allocator>::template rebind_alloc<
                                      std::pair<Key const, Tree>>,
                                  IndexThreshold>;
};

} // namespace detail

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, class Allocator = std::allocator<void>,
          std::size_t IndexThreshold = 16>
using assoc_tree =
    tree<Payload,
         detail::assoc_binder<Key, Hash, KeyEqual, Allocator, IndexThreshold>::template type>;

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, class Allocator = std::allocator<void>,
          std::size_t IndexThreshold = 16>
using assoc_forest =
    typename assoc_tree<Key, Payload, Hash, KeyEqual, Allocator, IndexThreshold>::children_type;

namespace pmr {

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, std::size_t IndexThreshold = 16>
using assoc_tree =
    bq::assoc_tree<Key, Payload, Hash, KeyEqual, std::pmr::polymorphic_allocator<>, IndexThreshold>;

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, std::size_t IndexThreshold = 16>
using assoc_forest = bq::assoc_forest<Key, Payload, Hash, KeyEqual,
                                      std::pmr::polymorphic_allocator<>, IndexThreshold>;

} // namespace pmr

namespace detail::doc {

template <class Allocator>
struct payload_allocator {
    using type = std::allocator_traits<Allocator>::template rebind_alloc<std::byte>;
};

template <class T>
struct payload_allocator<std::allocator<T>> {
    using type = bq::aligned_allocator<std::byte>;
};

template <class T>
struct payload_allocator<std::pmr::polymorphic_allocator<T>> {
    using type = bq::pmr::aligned_allocator<std::byte>;
};

struct key_hash {
    using is_transparent = void;

    std::size_t operator()(std::string_view key) const noexcept {
        return std::hash<std::string_view>{}(key);
    }
};

struct key_equal {
    using is_transparent = void;

    bool operator()(std::string_view lhs, std::string_view rhs) const noexcept {
        return lhs == rhs;
    }
};

template <class Allocator>
using key =
    std::basic_string<char, std::char_traits<char>,
                      typename std::allocator_traits<Allocator>::template rebind_alloc<char>>;

template <class Allocator>
using payload = bq::flexarray<std::byte, void, typename payload_allocator<Allocator>::type>;

} // namespace detail::doc

template <class Allocator, std::size_t IndexThreshold>
using basic_doc =
    assoc_tree<detail::doc::key<Allocator>, detail::doc::payload<Allocator>, detail::doc::key_hash,
               detail::doc::key_equal, Allocator, IndexThreshold>;

namespace pmr {

template <std::size_t IndexThreshold>
using basic_doc = bq::basic_doc<std::pmr::polymorphic_allocator<>, IndexThreshold>;

} // namespace pmr

using doc = basic_doc<std::allocator<void>, 16>;

[[nodiscard]] inline doc
make_doc(std::initializer_list<detail::tree_init_operation<doc>> operations) {
    return make_tree<doc>(operations);
}

} // namespace bq
