#pragma once

#include <bq/allocator.hpp>
#include <bq/compact_vector.hpp>
#include <bq/detail/boost_prologue.hpp>
#include <bq/detail/config.hpp>

#include <boost/intrusive/unordered_set.hpp>

#include <algorithm>
#include <bit>
#include <compare>
#include <concepts>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

template <class C>
concept order_container =
    requires {
        typename C::allocator_type;
        typename C::value_type;
    } && std::constructible_from<C, typename C::allocator_type const&> &&
    std::is_nothrow_move_constructible_v<C> &&
    requires(C& c, C const& cc, typename C::value_type value, std::size_t count) {
        { cc.get_allocator() } -> std::convertible_to<typename C::allocator_type>;
        c.swap(c);
        { c.data() } -> std::same_as<typename C::value_type*>;
        { cc.size() } -> std::convertible_to<std::size_t>;
        { cc.max_size() } -> std::convertible_to<std::size_t>;
        { cc.empty() } -> std::convertible_to<bool>;
        { cc.capacity() } -> std::convertible_to<std::size_t>;
        c.reserve(count);
        c.shrink_to_fit();
        c.clear();
        { c.begin() } -> std::contiguous_iterator;
        { c.end() } -> std::contiguous_iterator;
        { cc.begin() } -> std::contiguous_iterator;
        { cc.end() } -> std::contiguous_iterator;
        c.insert(cc.begin(), value);
        c.erase(cc.begin(), cc.end());
    };

namespace detail::ordered {

struct node_base;

using slot = node_base*;

struct node_base {
    slot* position;
};

using index_hook = boost::intrusive::unordered_set_base_hook<
    boost::intrusive::link_mode<boost::intrusive::normal_link>>;

template <class Value>
struct node : node_base, index_hook {
    node() noexcept : node_base{nullptr} {}
    node(node const&) = delete;
    node& operator=(node const&) = delete;
    ~node() {}

    std::size_t hash = 0;
    union {
        Value value;
    };
};

struct stored_hash {
    template <class Value>
    std::size_t operator()(node<Value> const& n) const noexcept {
        return n.hash;
    }

    std::size_t operator()(std::size_t hash) const noexcept { return hash; }
};

struct never_equal {
    template <class Value>
    bool operator()(node<Value> const&, node<Value> const&) const noexcept {
        return false;
    }
};

template <class Node>
struct hash_index {
    using set_type = boost::intrusive::unordered_multiset<
        Node, boost::intrusive::base_hook<index_hook>, boost::intrusive::hash<stored_hash>,
        boost::intrusive::equal<never_equal>, boost::intrusive::power_2_buckets<true>,
        boost::intrusive::constant_time_size<false>, boost::intrusive::size_type<std::size_t>>;
    using bucket_type = typename set_type::bucket_type;
    using bucket_traits = typename set_type::bucket_traits;

    hash_index(bucket_type* buckets, std::size_t count)
        : buckets(buckets), set(bucket_traits(buckets, count)) {}

    bucket_type* buckets;
    set_type set;
};

template <class T>
concept transparent = requires { typename T::is_transparent; };

template <class Allocator, template <class, class> class OrderContainer>
using order_of =
    OrderContainer<slot, typename std::allocator_traits<Allocator>::template rebind_alloc<slot>>;

// Whether the destructor may skip destroying elements when the resource ignores deallocation.
template <class Key, class Mapped, class Allocator, template <class, class> class OrderContainer,
          class Self>
consteval bool releases_elements() {
    return pmr::releasable<Key> && releasable_element<Mapped, Self> &&
           pmr::releasable<order_of<Allocator, OrderContainer>> && allocator::pmr_family<Allocator>;
}

template <class Key, class Mapped, class Hash, class KeyEqual, class Allocator,
          template <class, class> class OrderContainer, std::size_t IndexThreshold, bool UniqueKeys>
class table {
    using alloc_traits = std::allocator_traits<Allocator>;

public:
    using key_type = Key;
    using mapped_type = Mapped;
    using value_type = std::pair<Key const, Mapped>;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;
    using hasher = Hash;
    using key_equal = KeyEqual;
    using allocator_type = Allocator;
    using reference = value_type&;
    using const_reference = value_type const&;
    using pointer = value_type*;
    using const_pointer = value_type const*;

    static_assert(std::is_same_v<typename alloc_traits::value_type, value_type>,
                  "Allocator::value_type must be std::pair<Key const, Mapped>");
    static_assert(std::is_same_v<typename alloc_traits::pointer, value_type*>,
                  "allocators with fancy pointers are not supported");

private:
    using node = detail::ordered::node<value_type>;
    using index_type = hash_index<node>;
    using bucket_type = typename index_type::bucket_type;
    using order_type = order_of<Allocator, OrderContainer>;

    static_assert(order_container<order_type>,
                  "OrderContainer<slot, Allocator> must satisfy bq::order_container");
    static_assert(std::is_same_v<typename order_type::value_type, slot>,
                  "OrderContainer<T, Allocator>::value_type must be T");

    template <class T>
    using rebound = typename alloc_traits::template rebind_alloc<T>;
    template <class T>
    using rebound_traits = std::allocator_traits<rebound<T>>;

    static constexpr bool transparent_lookup = transparent<Hash> && transparent<KeyEqual>;

    template <class K>
    static constexpr bool lookup_key =
        std::same_as<std::remove_cvref_t<K>, Key> ||
        (transparent_lookup && std::is_invocable_r_v<std::size_t, Hash const&, K const&>);

    static node* as_node(node_base* base) noexcept { return static_cast<node*>(base); }

public:
    template <bool Const>
    class basic_key_iterator;

    template <bool Const>
    class basic_iterator {
        friend table;
        template <bool>
        friend class basic_iterator;

        slot* slot_ = nullptr;

        explicit basic_iterator(slot* position) noexcept : slot_(position) {}

    public:
        using iterator_concept = std::random_access_iterator_tag;
        using iterator_category = std::random_access_iterator_tag;
        using value_type = table::value_type;
        using difference_type = std::ptrdiff_t;
        using pointer = std::conditional_t<Const, value_type const*, value_type*>;
        using reference = std::conditional_t<Const, value_type const&, value_type&>;

        basic_iterator() = default;

        template <bool OtherConst>
            requires(Const && !OtherConst)
        basic_iterator(basic_iterator<OtherConst> other) noexcept : slot_(other.slot_) {}

        template <bool OtherConst>
            requires(Const || !OtherConst)
        explicit basic_iterator(basic_key_iterator<OtherConst> match) noexcept
            : slot_(match.node_->position) {}

        reference operator*() const noexcept { return as_node(*slot_)->value; }

        pointer operator->() const noexcept { return std::addressof(**this); }

        reference operator[](difference_type n) const noexcept { return *(*this + n); }

        basic_iterator& operator++() noexcept { return *this += 1; }

        basic_iterator operator++(int) noexcept { return std::exchange(*this, *this + 1); }

        basic_iterator& operator--() noexcept { return *this -= 1; }

        basic_iterator operator--(int) noexcept { return std::exchange(*this, *this - 1); }

        basic_iterator& operator+=(difference_type n) noexcept {
            slot_ += n;
            return *this;
        }

        basic_iterator& operator-=(difference_type n) noexcept { return *this += -n; }

        friend basic_iterator operator+(basic_iterator it, difference_type n) noexcept {
            return it += n;
        }

        friend basic_iterator operator+(difference_type n, basic_iterator it) noexcept {
            return it += n;
        }

        friend basic_iterator operator-(basic_iterator it, difference_type n) noexcept {
            return it -= n;
        }

        friend difference_type operator-(basic_iterator const& lhs,
                                         basic_iterator const& rhs) noexcept {
            return lhs.slot_ - rhs.slot_;
        }

        friend bool operator==(basic_iterator const& lhs, basic_iterator const& rhs) noexcept {
            return lhs.slot_ == rhs.slot_;
        }

        friend std::strong_ordering operator<=>(basic_iterator const& lhs,
                                                basic_iterator const& rhs) noexcept {
            return std::compare_three_way{}(lhs.slot_, rhs.slot_);
        }
    };

    template <bool Const>
    class basic_key_iterator {
        friend table;
        template <bool>
        friend class basic_key_iterator;
        template <bool>
        friend class basic_iterator;

        table const* table_ = nullptr;
        node* node_ = nullptr;

        basic_key_iterator(table const* owner, node* match) noexcept
            : table_(owner), node_(match) {}

    public:
        using iterator_concept = std::forward_iterator_tag;
        using iterator_category = std::forward_iterator_tag;
        using value_type = table::value_type;
        using difference_type = std::ptrdiff_t;
        using pointer = std::conditional_t<Const, value_type const*, value_type*>;
        using reference = std::conditional_t<Const, value_type const&, value_type&>;

        basic_key_iterator() = default;

        template <bool OtherConst>
            requires(Const && !OtherConst)
        basic_key_iterator(basic_key_iterator<OtherConst> other) noexcept
            : table_(other.table_), node_(other.node_) {}

        reference operator*() const noexcept { return node_->value; }

        pointer operator->() const noexcept { return std::addressof(node_->value); }

        basic_key_iterator& operator++() {
            node_ = table_->next_match(node_);
            return *this;
        }

        basic_key_iterator operator++(int) {
            auto old = *this;
            ++*this;
            return old;
        }

        friend bool operator==(basic_key_iterator const& lhs,
                               basic_key_iterator const& rhs) noexcept {
            return lhs.node_ == rhs.node_;
        }
    };

    using iterator = basic_iterator<false>;
    using const_iterator = basic_iterator<true>;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;
    using key_iterator = basic_key_iterator<false>;
    using const_key_iterator = basic_key_iterator<true>;
    using key_range = std::ranges::subrange<key_iterator>;
    using const_key_range = std::ranges::subrange<const_key_iterator>;

private:
    using insert_result = std::conditional_t<UniqueKeys, std::pair<iterator, bool>, iterator>;

public:
    table() = default;

    explicit table(allocator_type const& alloc) noexcept(
        std::is_nothrow_default_constructible_v<Hash> &&
        std::is_nothrow_default_constructible_v<KeyEqual>)
        : order_(order_allocator(alloc)) {}

    explicit table(Hash const& hash, KeyEqual const& equal = KeyEqual(),
                   allocator_type const& alloc = allocator_type())
        : hash_(hash), key_eq_(equal), order_(order_allocator(alloc)) {}

    template <std::input_iterator It, std::sentinel_for<It> S>
    table(It first, S last, Hash const& hash = Hash(), KeyEqual const& equal = KeyEqual(),
          allocator_type const& alloc = allocator_type())
        : table(hash, equal, alloc) {
        fill(std::move(first), std::move(last));
    }

    template <std::input_iterator It, std::sentinel_for<It> S>
    table(It first, S last, allocator_type const& alloc) : table(Hash(), KeyEqual(), alloc) {
        fill(std::move(first), std::move(last));
    }

    table(std::initializer_list<value_type> init, Hash const& hash = Hash(),
          KeyEqual const& equal = KeyEqual(), allocator_type const& alloc = allocator_type())
        : table(init.begin(), init.end(), hash, equal, alloc) {}

    table(std::initializer_list<value_type> init, allocator_type const& alloc)
        : table(init.begin(), init.end(), alloc) {}

    table(table const& other)
        : table(other, alloc_traits::select_on_container_copy_construction(other.get_allocator())) {
    }

    table(table const& other, std::type_identity_t<allocator_type> const& alloc)
        : hash_(other.hash_), key_eq_(other.key_eq_), order_(order_allocator(alloc)) {
        append_all(other);
    }

    table(table&& other) noexcept(std::is_nothrow_copy_constructible_v<Hash> &&
                                  std::is_nothrow_copy_constructible_v<KeyEqual>)
        : hash_(other.hash_), key_eq_(other.key_eq_), order_(std::move(other.order_)),
          index_(std::exchange(other.index_, nullptr)) {
        renumber_if_relocated();
    }

    table(table&& other, std::type_identity_t<allocator_type> const& alloc)
        : hash_(other.hash_), key_eq_(other.key_eq_), order_(order_allocator(alloc)) {
        if (get_allocator() == other.get_allocator()) {
            take_storage_from(other);
        } else {
            append_all(std::move(other));
            other.clear();
        }
    }

    table& operator=(table const& other) {
        if (this == &other) {
            return *this;
        }
        using propagate = alloc_traits::propagate_on_container_copy_assignment;
        table copy(other, propagate::value ? other.get_allocator() : get_allocator());
        replace_with<propagate>(copy);
        return *this;
    }

    table& operator=(table&& other) noexcept(
        (alloc_traits::propagate_on_container_move_assignment::value ||
         alloc_traits::is_always_equal::value) &&
        std::is_nothrow_copy_assignable_v<Hash> && std::is_nothrow_copy_assignable_v<KeyEqual>) {
        if (this == &other) {
            return *this;
        }
        if (can_take_nodes_from(other)) {
            replace_with<typename alloc_traits::propagate_on_container_move_assignment>(other);
        } else {
            table moved(std::move(other), get_allocator());
            replace_with<std::false_type>(moved);
        }
        return *this;
    }

    table& operator=(std::initializer_list<value_type> init) {
        return *this = table(init, hash_, key_eq_, get_allocator());
    }

    ~table() {
        if constexpr (releases_elements<Key, Mapped, Allocator, OrderContainer, table>()) {
            if (!empty() && allocator::ignores_deallocation(get_allocator().resource())) {
                return;
            }
        }
        clear();
    }

    [[nodiscard]] allocator_type get_allocator() const noexcept {
        return allocator_type(order_.get_allocator());
    }

    [[nodiscard]] hasher hash_function() const { return hash_; }

    [[nodiscard]] key_equal key_eq() const { return key_eq_; }

    [[nodiscard]] iterator begin() noexcept { return iterator(begin_slot()); }

    [[nodiscard]] const_iterator begin() const noexcept { return const_iterator(begin_slot()); }

    [[nodiscard]] iterator end() noexcept { return iterator(end_slot()); }

    [[nodiscard]] const_iterator end() const noexcept { return const_iterator(end_slot()); }

    [[nodiscard]] const_iterator cbegin() const noexcept { return begin(); }

    [[nodiscard]] const_iterator cend() const noexcept { return end(); }

    [[nodiscard]] reverse_iterator rbegin() noexcept { return reverse_iterator(end()); }

    [[nodiscard]] const_reverse_iterator rbegin() const noexcept {
        return const_reverse_iterator(end());
    }

    [[nodiscard]] reverse_iterator rend() noexcept { return reverse_iterator(begin()); }

    [[nodiscard]] const_reverse_iterator rend() const noexcept {
        return const_reverse_iterator(begin());
    }

    [[nodiscard]] const_reverse_iterator crbegin() const noexcept { return rbegin(); }

    [[nodiscard]] const_reverse_iterator crend() const noexcept { return rend(); }

    [[nodiscard]] bool empty() const noexcept { return order_.empty(); }

    [[nodiscard]] size_type size() const noexcept { return order_.size(); }

    [[nodiscard]] size_type max_size() const noexcept {
        return std::min<size_type>(order_.max_size(),
                                   rebound_traits<node>::max_size(allocator_for<node>()));
    }

    [[nodiscard]] size_type capacity() const noexcept { return order_.capacity(); }

    void reserve(size_type count) {
        order_.reserve(count);
        renumber_if_relocated();
    }

    void shrink_to_fit() {
        order_.shrink_to_fit();
        renumber_if_relocated();
    }

    void clear() noexcept {
        destroy_index();
        destroy_nodes();
        order_.clear();
    }

    [[nodiscard]] reference operator[](size_type n) noexcept {
        return as_node(begin_slot()[n])->value;
    }

    [[nodiscard]] const_reference operator[](size_type n) const noexcept {
        return as_node(begin_slot()[n])->value;
    }

    [[nodiscard]] reference at(size_type n) {
        check_position(n);
        return (*this)[n];
    }

    [[nodiscard]] const_reference at(size_type n) const {
        check_position(n);
        return (*this)[n];
    }

    [[nodiscard]] reference front() noexcept { return (*this)[0]; }

    [[nodiscard]] const_reference front() const noexcept { return (*this)[0]; }

    [[nodiscard]] reference back() noexcept { return (*this)[size() - 1]; }

    [[nodiscard]] const_reference back() const noexcept { return (*this)[size() - 1]; }

    template <class K, class... Args>
    insert_result emplace(const_iterator pos, K&& key, Args&&... args) {
        return emplace_at(index_of(pos), std::forward<K>(key), std::forward<Args>(args)...);
    }

    template <class K, class... Args>
        requires UniqueKeys
    std::pair<iterator, bool> try_emplace(const_iterator pos, K&& key, Args&&... args) {
        return emplace_at(index_of(pos), std::forward<K>(key), std::forward<Args>(args)...);
    }

    insert_result insert(const_iterator pos, value_type const& value) {
        return emplace_at(index_of(pos), value.first, value.second);
    }

    insert_result insert(const_iterator pos, value_type&& value) {
        return emplace_at(index_of(pos), value.first, std::move(value.second));
    }

    template <std::input_iterator It, std::sentinel_for<It> S>
    iterator insert(const_iterator pos, It first, S last) {
        size_type const at = index_of(pos);
        size_type const before = size();
        try {
            append_range(std::move(first), std::move(last));
        } catch (...) {
            rotate_appended(at, before);
            throw;
        }
        rotate_appended(at, before);
        return begin() + static_cast<difference_type>(at);
    }

    iterator insert(const_iterator pos, std::initializer_list<value_type> init) {
        return insert(pos, init.begin(), init.end());
    }

    template <class K, class... Args>
    std::conditional_t<UniqueKeys, std::pair<iterator, bool>, reference>
    emplace_back(K&& key, Args&&... args) {
        if constexpr (UniqueKeys) {
            return emplace_at(size(), std::forward<K>(key), std::forward<Args>(args)...);
        } else {
            return *emplace_at(size(), std::forward<K>(key), std::forward<Args>(args)...);
        }
    }

    std::conditional_t<UniqueKeys, std::pair<iterator, bool>, void>
    push_back(value_type const& value) {
        if constexpr (UniqueKeys) {
            return insert(end(), value);
        } else {
            insert(end(), value);
        }
    }

    std::conditional_t<UniqueKeys, std::pair<iterator, bool>, void> push_back(value_type&& value) {
        if constexpr (UniqueKeys) {
            return insert(end(), std::move(value));
        } else {
            insert(end(), std::move(value));
        }
    }

    void pop_back() noexcept { erase(end() - 1); }

    iterator erase(iterator pos) noexcept { return erase(const_iterator(pos)); }

    iterator erase(const_iterator pos) noexcept { return erase(pos, std::next(pos)); }

    iterator erase(const_iterator first, const_iterator last) noexcept {
        slot* const from = first.slot_;
        slot* const to = last.slot_;
        if (from == to) {
            return iterator(from);
        }
        for (slot* s = from; s != to; ++s) {
            node* const n = as_node(*s);
            unlink(n);
            destroy_node(n);
        }
        order_.erase(order_position(from), order_position(to));
        renumber(from, end_slot());
        return iterator(from);
    }

    size_type erase(key_type const& key) { return erase_key(key); }

    template <class K>
        requires transparent_lookup && (!std::is_convertible_v<K, iterator>) &&
                 (!std::is_convertible_v<K, const_iterator>)
    size_type erase(K&& key) {
        return erase_key(key);
    }

    template <class K>
    std::conditional_t<UniqueKeys, bool, void> rekey(const_iterator pos, K&& key)
        requires std::is_nothrow_move_constructible_v<Key> && std::constructible_from<Key, K&&>
    {
        node* const n = as_node(*pos.slot_);
        allocator_type values = get_allocator();
        Key fresh = std::make_obj_using_allocator<Key>(values, std::forward<K>(key));
        std::size_t const hash = hash_(std::as_const(fresh));
        if constexpr (UniqueKeys) {
            node* const found = find_node(fresh, hash);
            if (found && found != n) {
                return false;
            }
        }
        if (!index_ && size() > std::max<size_type>(IndexThreshold, 1) &&
            hash_differs_from_another(index_of(pos), hash)) {
            build_index(size());
        }
        unlink(n);
        Key* const old = const_cast<Key*>(std::addressof(n->value.first));
        alloc_traits::destroy(values, old);
        std::construct_at(old, std::move(fresh));
        n->hash = hash;
        link(n);
        if constexpr (UniqueKeys) {
            return true;
        }
    }

    [[nodiscard]] iterator find(key_type const& key) { return iterator(find_impl(key)); }

    [[nodiscard]] const_iterator find(key_type const& key) const {
        return const_iterator(find_impl(key));
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] iterator find(K const& key) {
        return iterator(find_impl(key));
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] const_iterator find(K const& key) const {
        return const_iterator(find_impl(key));
    }

    [[nodiscard]] key_range equal_range(key_type const& key) {
        return equal_range_impl<key_iterator>(key);
    }

    [[nodiscard]] const_key_range equal_range(key_type const& key) const {
        return equal_range_impl<const_key_iterator>(key);
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] key_range equal_range(K const& key) {
        return equal_range_impl<key_iterator>(key);
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] const_key_range equal_range(K const& key) const {
        return equal_range_impl<const_key_iterator>(key);
    }

    [[nodiscard]] iterator find_nth(key_type const& key, difference_type index) {
        return iterator(find_nth_impl(key, index));
    }

    [[nodiscard]] const_iterator find_nth(key_type const& key, difference_type index) const {
        return const_iterator(find_nth_impl(key, index));
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] iterator find_nth(K const& key, difference_type index) {
        return iterator(find_nth_impl(key, index));
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] const_iterator find_nth(K const& key, difference_type index) const {
        return const_iterator(find_nth_impl(key, index));
    }

    [[nodiscard]] size_type count(key_type const& key) const { return count_impl(key); }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] size_type count(K const& key) const {
        return count_impl(key);
    }

    [[nodiscard]] bool contains(key_type const& key) const {
        return find_node(key, hash_(key)) != nullptr;
    }

    template <class K>
        requires transparent_lookup
    [[nodiscard]] bool contains(K const& key) const {
        return find_node(key, hash_(key)) != nullptr;
    }

    [[nodiscard]] bool has_duplicate_keys() const {
        if constexpr (UniqueKeys) {
            return false;
        } else {
            for (slot* s = begin_slot(); s != end_slot(); ++s) {
                if (next_match(as_node(*s))) {
                    return true;
                }
            }
            return false;
        }
    }

    void swap(table& other) noexcept(std::is_nothrow_swappable_v<Hash> &&
                                     std::is_nothrow_swappable_v<KeyEqual>) {
        std::ranges::swap(hash_, other.hash_);
        std::ranges::swap(key_eq_, other.key_eq_);
        order_.swap(other.order_);
        std::ranges::swap(index_, other.index_);
        renumber_if_relocated();
        other.renumber_if_relocated();
    }

    friend void swap(table& lhs, table& rhs) noexcept(noexcept(lhs.swap(rhs))) { lhs.swap(rhs); }

    friend bool operator==(table const& lhs, table const& rhs) {
        return lhs.size() == rhs.size() && std::equal(lhs.begin(), lhs.end(), rhs.begin());
    }

private:
    static typename order_type::allocator_type
    order_allocator(allocator_type const& alloc) noexcept {
        return typename order_type::allocator_type(alloc);
    }

    template <class T>
    rebound<T> allocator_for() const noexcept {
        return rebound<T>(order_.get_allocator());
    }

    slot* begin_slot() const noexcept { return const_cast<slot*>(std::to_address(order_.data())); }

    slot* end_slot() const noexcept { return begin_slot() + order_.size(); }

    auto order_position(slot const* s) const noexcept {
        return order_.begin() + (s - begin_slot());
    }

    size_type index_of(const_iterator pos) const noexcept {
        return static_cast<size_type>(pos.slot_ - begin_slot());
    }

    void check_position(size_type n) const {
        if (n >= size()) {
            throw std::out_of_range("bq::ordered_multimap::at");
        }
    }

    bool can_take_nodes_from(table const& other) const noexcept {
        if constexpr (alloc_traits::propagate_on_container_move_assignment::value) {
            return true;
        } else {
            return get_allocator() == other.get_allocator();
        }
    }

    template <class PropagateAllocator = std::false_type>
    void take_storage_from(table& other) noexcept {
        if constexpr (PropagateAllocator::value) {
            std::destroy_at(std::addressof(order_));
            std::construct_at(std::addressof(order_), std::move(other.order_));
        } else {
            order_.swap(other.order_);
        }
        index_ = std::exchange(other.index_, nullptr);
        renumber_if_relocated();
    }

    template <class PropagateAllocator>
    void replace_with(table& other) {
        clear();
        hash_ = other.hash_;
        key_eq_ = other.key_eq_;
        take_storage_from<PropagateAllocator>(other);
    }

    static void renumber(slot* first, slot* last) noexcept {
        for (; first != last; ++first) {
            (*first)->position = first;
        }
    }

    void renumber_if_relocated() noexcept {
        slot* const first = begin_slot();
        if (!order_.empty() && (*first)->position != first) {
            renumber(first, end_slot());
        }
    }

    void renumber_from(slot const* old_data, size_type first_index) noexcept {
        slot* const data = begin_slot();
        renumber(data == old_data ? data + first_index : data, end_slot());
    }

    template <class... Args>
    node* create_node(Args&&... args) {
        rebound<node> nodes = allocator_for<node>();
        node* const n = rebound_traits<node>::allocate(nodes, 1);
        std::construct_at(n);
        try {
            allocator_type values = get_allocator();
            alloc_traits::construct(values, std::addressof(n->value), std::forward<Args>(args)...);
        } catch (...) {
            std::destroy_at(n);
            rebound_traits<node>::deallocate(nodes, n, 1);
            throw;
        }
        return n;
    }

    void destroy_node(node* n) noexcept {
        allocator_type values = get_allocator();
        alloc_traits::destroy(values, std::addressof(n->value));
        std::destroy_at(n);
        rebound<node> nodes = allocator_for<node>();
        rebound_traits<node>::deallocate(nodes, n, 1);
    }

    void destroy_nodes() noexcept {
        for (slot* s = begin_slot(); s != end_slot(); ++s) {
            destroy_node(as_node(*s));
        }
    }

    bucket_type* allocate_buckets(size_type count) {
        rebound<bucket_type> buckets = allocator_for<bucket_type>();
        bucket_type* const first = rebound_traits<bucket_type>::allocate(buckets, count);
        std::uninitialized_value_construct_n(first, count);
        return first;
    }

    void deallocate_buckets(bucket_type* first, size_type count) noexcept {
        std::destroy_n(first, count);
        rebound<bucket_type> buckets = allocator_for<bucket_type>();
        rebound_traits<bucket_type>::deallocate(buckets, first, count);
    }

    void build_index(size_type count) {
        size_type const bucket_count = std::bit_ceil(std::max<size_type>(count, 2));
        bucket_type* const buckets = allocate_buckets(bucket_count);
        rebound<index_type> indexes = allocator_for<index_type>();
        index_type* index;
        try {
            index = rebound_traits<index_type>::allocate(indexes, 1);
        } catch (...) {
            deallocate_buckets(buckets, bucket_count);
            throw;
        }
        std::construct_at(index, buckets, bucket_count);
        for (slot* s = begin_slot(); s != end_slot(); ++s) {
            index->set.insert(*as_node(*s));
        }
        index_ = index;
    }

    void grow_index(size_type count) {
        size_type const old_count = index_->set.bucket_count();
        if (count <= old_count) {
            return;
        }
        size_type const new_count = old_count * 2;
        bucket_type* const buckets = allocate_buckets(new_count);
        bucket_type* const old = std::exchange(index_->buckets, buckets);
        index_->set.rehash(typename index_type::bucket_traits(buckets, new_count));
        deallocate_buckets(old, old_count);
    }

    void destroy_index() noexcept {
        if (!index_) {
            return;
        }
        bucket_type* const buckets = index_->buckets;
        size_type const bucket_count = index_->set.bucket_count();
        std::destroy_at(index_);
        rebound<index_type> indexes = allocator_for<index_type>();
        rebound_traits<index_type>::deallocate(indexes, index_, 1);
        deallocate_buckets(buckets, bucket_count);
        index_ = nullptr;
    }

    bool all_hashes_equal() const noexcept {
        return std::adjacent_find(begin_slot(), end_slot(), [](slot a, slot b) {
                   return as_node(a)->hash != as_node(b)->hash;
               }) == end_slot();
    }

    bool hash_differs_from_another(size_type at, std::size_t hash) const noexcept {
        return as_node(begin_slot()[at == 0 ? 1 : 0])->hash != hash;
    }

    bool hashes_differ_after_insert_at(size_type at) const noexcept {
        if (size() == IndexThreshold + 1) {
            return !all_hashes_equal();
        }
        return hash_differs_from_another(at, as_node(begin_slot()[at])->hash);
    }

    void prepare_index_after_insert_at(size_type at) {
        if (index_) {
            grow_index(size());
        } else if (size() > IndexThreshold && hashes_differ_after_insert_at(at)) {
            build_index(size());
        }
    }

    void link(node* n) noexcept {
        if (index_) {
            index_->set.insert(*n);
        }
    }

    void unlink(node* n) noexcept {
        if (index_) {
            index_->set.erase(index_->set.iterator_to(*n));
        }
    }

    void insert_slot(slot const* at, node* n) {
        try {
            order_.insert(order_position(at), n);
        } catch (...) {
            destroy_node(n);
            throw;
        }
    }

    insert_result finish_insert(size_type at, node* n, std::size_t hash) {
        n->hash = hash;
        slot* const old_data = begin_slot();
        insert_slot(old_data + at, n);
        slot* const inserted = begin_slot() + at;
        bool const was_indexed = index_ != nullptr;
        try {
            prepare_index_after_insert_at(at);
        } catch (...) {
            order_.erase(order_position(inserted), order_position(inserted + 1));
            renumber_from(old_data, at);
            destroy_node(n);
            throw;
        }
        renumber_from(old_data, at);
        if (was_indexed) {
            link(n);
        }
        if constexpr (UniqueKeys) {
            return {iterator(inserted), true};
        } else {
            return iterator(inserted);
        }
    }

    template <class K, class... Args>
    node* create_entry(K&& key, Args&&... args) {
        return create_node(std::piecewise_construct, std::forward_as_tuple(std::forward<K>(key)),
                           std::forward_as_tuple(std::forward<Args>(args)...));
    }

    template <class K, class... Args>
    insert_result emplace_at(size_type at, K&& key, Args&&... args) {
        if constexpr (lookup_key<K>) {
            std::size_t const hash = hash_(std::as_const(key));
            if constexpr (UniqueKeys) {
                if (node* const found = find_node(key, hash)) {
                    return {iterator(found->position), false};
                }
            }
            node* const n = create_entry(std::forward<K>(key), std::forward<Args>(args)...);
            return finish_insert(at, n, hash);
        } else if constexpr (UniqueKeys) {
            Key fresh = std::make_obj_using_allocator<Key>(get_allocator(), std::forward<K>(key));
            return emplace_at(at, std::move(fresh), std::forward<Args>(args)...);
        } else {
            node* const n = create_entry(std::forward<K>(key), std::forward<Args>(args)...);
            std::size_t hash;
            try {
                hash = hash_(std::as_const(n->value.first));
            } catch (...) {
                destroy_node(n);
                throw;
            }
            return finish_insert(at, n, hash);
        }
    }

    template <class It, class S>
    void append_range(It first, S last) {
        for (; first != last; ++first) {
            auto&& value = *first;
            emplace_at(size(), std::forward_like<decltype(value)>(value.first),
                       std::forward_like<decltype(value)>(value.second));
        }
    }

    template <class It, class S>
    void fill(It first, S last) {
        try {
            append_range(std::move(first), std::move(last));
        } catch (...) {
            clear();
            throw;
        }
    }

    void rotate_appended(size_type at, size_type before) noexcept {
        slot* const first = begin_slot() + at;
        std::rotate(first, begin_slot() + before, end_slot());
        renumber(first, end_slot());
    }

    template <class Source>
    void append_all(Source&& other) {
        if (other.empty()) {
            return;
        }
        try {
            reserve(other.size());
            for (slot* s = other.begin_slot(); s != other.end_slot(); ++s) {
                node* const from = as_node(*s);
                node* const n = create_node(std::forward_like<Source>(from->value));
                n->hash = from->hash;
                insert_slot(end_slot(), n);
            }
            renumber(begin_slot(), end_slot());
            if (size() > IndexThreshold && !all_hashes_equal()) {
                build_index(size());
            }
        } catch (...) {
            clear();
            throw;
        }
    }

    template <class K>
    bool matches(node const& n, std::size_t hash, K const& key) const {
        return n.hash == hash && key_eq_(key, n.value.first);
    }

    template <class K>
    node* find_node(K const& key, std::size_t hash) const {
        if (index_) {
            auto& set = index_->set;
            auto const bucket = set.bucket(hash, stored_hash{});
            for (auto it = set.begin(bucket), last = set.end(bucket); it != last; ++it) {
                if (matches(*it, hash, key)) {
                    return std::addressof(*it);
                }
            }
            return nullptr;
        }
        for (slot* s = begin_slot(); s != end_slot(); ++s) {
            node* const n = as_node(*s);
            if (matches(*n, hash, key)) {
                return n;
            }
        }
        return nullptr;
    }

    node* next_match(node* current) const {
        if (index_) {
            auto& set = index_->set;
            auto const last = set.end(set.bucket(current->hash, stored_hash{}));
            for (auto it = std::next(set.local_iterator_to(*current)); it != last; ++it) {
                if (matches(*it, current->hash, current->value.first)) {
                    return std::addressof(*it);
                }
            }
            return nullptr;
        }
        for (slot* s = current->position + 1; s != end_slot(); ++s) {
            node* const n = as_node(*s);
            if (matches(*n, current->hash, current->value.first)) {
                return n;
            }
        }
        return nullptr;
    }

    template <class K>
    slot* find_impl(K const& key) const {
        node* const found = find_node(key, hash_(key));
        return found ? found->position : end_slot();
    }

    template <class K>
    slot* find_nth_impl(K const& key, difference_type index) const {
        std::size_t const hash = hash_(key);
        if (index_ && (index == 0 || index == -1)) {
            node* best = find_node(key, hash);
            if (!best) {
                return end_slot();
            }
            for (node* n = next_match(best); n; n = next_match(n)) {
                if (index == 0 ? n->position < best->position : best->position < n->position) {
                    best = n;
                }
            }
            return best->position;
        }
        if (index >= 0) {
            for (slot* s = begin_slot(); s != end_slot(); ++s) {
                node* const n = as_node(*s);
                if (matches(*n, hash, key) && index-- == 0) {
                    return s;
                }
            }
        } else {
            for (slot* s = end_slot(); s != begin_slot();) {
                node* const n = as_node(*--s);
                if (matches(*n, hash, key) && ++index == 0) {
                    return s;
                }
            }
        }
        return end_slot();
    }

    template <class It, class K>
    std::ranges::subrange<It> equal_range_impl(K const& key) const {
        node* const found = find_node(key, hash_(key));
        return {It(this, found), It(this, nullptr)};
    }

    template <class K>
    size_type count_impl(K const& key) const {
        auto const range = equal_range_impl<const_key_iterator>(key);
        return static_cast<size_type>(std::ranges::distance(range));
    }

    template <class K>
    size_type erase_key(K const& key) {
        auto const range = equal_range_impl<key_iterator>(key);
        slot* first = nullptr;
        size_type erased = 0;
        for (auto it = range.begin(); it != range.end();) {
            node* const n = it.node_;
            ++it;
            if (!first || n->position < first) {
                first = n->position;
            }
            n->position = nullptr;
            ++erased;
        }
        if (erased != 0) {
            compact(first);
        }
        return erased;
    }

    void compact(slot* first) noexcept {
        slot* out = first;
        for (slot* in = first; in != end_slot(); ++in) {
            node_base* const base = *in;
            if (base->position) {
                *out = base;
                base->position = out;
                ++out;
            } else {
                node* const n = as_node(base);
                unlink(n);
                destroy_node(n);
            }
        }
        order_.erase(order_position(out), std::as_const(order_).end());
    }

    BQ_NO_UNIQUE_ADDRESS Hash hash_{};
    BQ_NO_UNIQUE_ADDRESS KeyEqual key_eq_{};
    order_type order_;
    index_type* index_ = nullptr;
};

} // namespace detail::ordered

namespace pmr {

template <class Key, class Mapped, class Hash, class KeyEqual, class Allocator,
          template <class, class> class OrderContainer, std::size_t IndexThreshold, bool UniqueKeys>
inline constexpr bool releasable<bq::detail::ordered::table<
    Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer, IndexThreshold, UniqueKeys>> =
    bq::detail::ordered::releases_elements<
        Key, Mapped, Allocator, OrderContainer,
        bq::detail::ordered::table<Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer,
                                   IndexThreshold, UniqueKeys>>() &&
    releasable<Hash> && releasable<KeyEqual>;

} // namespace pmr

template <class Key, class Mapped, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          class Allocator = std::allocator<std::pair<Key const, Mapped>>,
          template <class, class> class OrderContainer = compact_vector,
          std::size_t IndexThreshold = 16>
using ordered_multimap = detail::ordered::table<Key, Mapped, Hash, KeyEqual, Allocator,
                                                OrderContainer, IndexThreshold, false>;

template <class Key, class Mapped, class Hash = std::hash<Key>, class KeyEqual = std::equal_to<Key>,
          class Allocator = std::allocator<std::pair<Key const, Mapped>>,
          template <class, class> class OrderContainer = compact_vector,
          std::size_t IndexThreshold = 16>
using ordered_map = detail::ordered::table<Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer,
                                           IndexThreshold, true>;

} // namespace bq
