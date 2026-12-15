#pragma once

#include <bq/codec/binary.hpp>
#include <bq/codec/scalar.hpp>
#include <bq/codec/text.hpp>
#include <bq/codec/tuple.hpp>
#include <bq/detail/boost_abi_pin.hpp>
#include <bq/flexarray.hpp>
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

template <class Key, class Hash, class KeyEqual, class Allocator,
          template <class, class> class OrderContainer, std::size_t IndexThreshold>
struct assoc_binder {
    template <class Tree>
    using type = ordered_multimap<Key, Tree, Hash, KeyEqual,
                                  typename std::allocator_traits<Allocator>::template rebind_alloc<
                                      std::pair<Key const, Tree>>,
                                  OrderContainer, IndexThreshold>;
};

} // namespace detail

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, class Allocator = std::allocator<void>,
          template <class, class> class OrderContainer = compact_vector,
          std::size_t IndexThreshold = 16>
using assoc_tree =
    tree<Payload, detail::assoc_binder<Key, Hash, KeyEqual, Allocator, OrderContainer,
                                       IndexThreshold>::template type>;

template <class Key, class Payload, class Hash = std::hash<Key>,
          class KeyEqual = std::equal_to<Key>, class Allocator = std::allocator<void>,
          template <class, class> class OrderContainer = compact_vector,
          std::size_t IndexThreshold = 16>
using assoc_forest = typename assoc_tree<Key, Payload, Hash, KeyEqual, Allocator, OrderContainer,
                                         IndexThreshold>::children_type;

namespace pmr {

template <
    class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
    template <class, class> class OrderContainer = compact_vector, std::size_t IndexThreshold = 16>
using assoc_tree = bq::assoc_tree<Key, Payload, Hash, KeyEqual, std::pmr::polymorphic_allocator<>,
                                  OrderContainer, IndexThreshold>;

template <
    class Key, class Payload, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
    template <class, class> class OrderContainer = compact_vector, std::size_t IndexThreshold = 16>
using assoc_forest =
    bq::assoc_forest<Key, Payload, Hash, KeyEqual, std::pmr::polymorphic_allocator<>,
                     OrderContainer, IndexThreshold>;

} // namespace pmr

namespace detail::doc {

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

} // namespace detail::doc

using doc =
    assoc_tree<std::string, flexarray<std::byte>, detail::doc::key_hash, detail::doc::key_equal>;

[[nodiscard]] inline doc
make_doc(std::initializer_list<detail::tree_init_operation<doc>> operations) {
    return make_tree<doc>(operations);
}

namespace pmr {

using doc = pmr::assoc_tree<std::pmr::string, pmr::flexarray<std::byte>, bq::detail::doc::key_hash,
                            bq::detail::doc::key_equal>;

[[nodiscard]] inline doc
make_doc(std::pmr::polymorphic_allocator<> allocator,
         std::initializer_list<bq::detail::tree_init_operation<doc>> operations) {
    return make_tree<doc>(allocator, operations);
}

} // namespace pmr

} // namespace bq
