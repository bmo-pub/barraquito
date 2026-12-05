#include <bq/flexarray.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <new>
#include <numeric>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::test::aligned_to;
using bq::test::block_alignment;
using bq::test::block_call;
using bq::test::counting_from;
using bq::test::counting_resource;
using bq::test::default_resource_scope;
using bq::test::inline_capacity_bytes;
using bq::test::resource_call;
using bq::test::switchable_resource;

constexpr std::size_t heap_ints = bq::test::heap_count<int>;
constexpr std::size_t heap_int_bytes = heap_ints * sizeof(int);
constexpr std::size_t heap_bytes = bq::test::heap_count<std::byte>;

struct counting_default {
    static inline int constructions = 0;
    std::uint8_t channels[3];
    float weight;

    counting_default() : channels{1, 2, 3}, weight(1) { ++constructions; }
};

struct throwing_size_range {
    int* first;
    int* last;

    int* begin() const noexcept { return first; }
    int* end() const noexcept { return last; }
    int* data() const noexcept { return first; }
    std::size_t size() const { throw std::runtime_error("size failure"); }
};

struct no_default {
    int value;

    explicit no_default(int v) : value(v) {}
};

struct const_member {
    int const value;
};

struct reference_member {
    int& value;
};

struct copy_constructor_deleted {
    copy_constructor_deleted(copy_constructor_deleted const&) = delete;
    copy_constructor_deleted& operator=(copy_constructor_deleted const&) = default;
};

struct nontrivial_destructor {
    ~nontrivial_destructor() {}
};

template <class T, bool Propagate>
class resource_allocator {
public:
    using value_type = T;
    using propagate_on_container_copy_assignment = std::bool_constant<Propagate>;
    using propagate_on_container_move_assignment = std::bool_constant<Propagate>;
    using propagate_on_container_swap = std::bool_constant<Propagate>;

    template <class U>
    struct rebind {
        using other = resource_allocator<U, Propagate>;
    };

    explicit resource_allocator(counting_resource& resource) noexcept : resource_(&resource) {}

    template <class U>
    resource_allocator(resource_allocator<U, Propagate> const& other) noexcept
        : resource_(other.resource()) {}

    counting_resource* resource() const noexcept { return resource_; }

    T* allocate(std::size_t n) { return static_cast<T*>(resource_->allocate(n * sizeof(T), 64)); }

    void deallocate(T* p, std::size_t n) noexcept { resource_->deallocate(p, n * sizeof(T), 64); }

    template <class U>
    friend bool operator==(resource_allocator const& a,
                           resource_allocator<U, Propagate> const& b) noexcept {
        return a.resource() == b.resource();
    }

private:
    counting_resource* resource_;
};

template <class T>
struct ticket_pointer {
    using element_type = T;

    T* address = nullptr;
    std::size_t ticket = 0;

    T& operator*() const noexcept { return *address; }
    T* operator->() const noexcept { return address; }

    friend bool operator==(ticket_pointer, ticket_pointer) = default;
};

class ticket_arena {
public:
    struct record {
        void* address;
        std::size_t bytes;
    };

    std::map<std::size_t, record> outstanding;
    std::size_t allocations = 0;
    std::size_t mismatched_releases = 0;

    std::pair<void*, std::size_t> allocate(std::size_t bytes) {
        void* address = ::operator new(bytes, std::align_val_t{32});
        outstanding.emplace(++allocations, record{address, bytes});
        return {address, allocations};
    }

    void deallocate(void* address, std::size_t ticket, std::size_t bytes) noexcept {
        auto found = outstanding.find(ticket);
        if (found == outstanding.end() || found->second.address != address ||
            found->second.bytes != bytes) {
            ++mismatched_releases;
            return;
        }
        ::operator delete(address, std::align_val_t{32});
        outstanding.erase(found);
    }
};

template <class T, template <class> class Pointer = ticket_pointer>
class ticket_allocator {
public:
    using value_type = T;
    using pointer = Pointer<T>;

    template <class U>
    struct rebind {
        using other = ticket_allocator<U, Pointer>;
    };

    explicit ticket_allocator(ticket_arena& arena) noexcept : arena_(&arena) {}

    template <class U>
    ticket_allocator(ticket_allocator<U, Pointer> const& other) noexcept : arena_(other.arena()) {}

    ticket_arena* arena() const noexcept { return arena_; }

    pointer allocate(std::size_t n) {
        auto [address, ticket] = arena_->allocate(n * sizeof(T));
        return {static_cast<T*>(address), ticket};
    }

    void deallocate(pointer p, std::size_t n) noexcept {
        arena_->deallocate(p.address, p.ticket, n * sizeof(T));
    }

    template <class U>
    friend bool operator==(ticket_allocator const& a,
                           ticket_allocator<U, Pointer> const& b) noexcept {
        return a.arena() == b.arena();
    }

private:
    ticket_arena* arena_;
};

template <class T>
struct tracked_pointer : ticket_pointer<T> {
    static inline long live = 0;

    tracked_pointer() noexcept { ++live; }
    tracked_pointer(T* address, std::size_t ticket) noexcept : ticket_pointer<T>{address, ticket} {
        ++live;
    }
    tracked_pointer(tracked_pointer const& other) noexcept : ticket_pointer<T>(other) { ++live; }
    tracked_pointer& operator=(tracked_pointer const&) = default;
    ~tracked_pointer() { --live; }
};

template <class T>
using tracked_allocator = ticket_allocator<T, tracked_pointer>;

constexpr std::size_t ticket_inline_capacity_bytes =
    sizeof(ticket_pointer<std::byte>) + sizeof(std::size_t) - 1;
constexpr std::size_t ticket_heap_ints = ticket_inline_capacity_bytes / sizeof(int) + 1;

template <class T>
using propagating_allocator = resource_allocator<T, true>;

template <class T>
using pmr_allocator = bq::pmr::aligned_allocator<T>;

template <class Array>
std::vector<typename Array::value_type> elements(Array const& array) {
    return {array.begin(), array.end()};
}

class input_counter {
public:
    using value_type = int;
    using difference_type = std::ptrdiff_t;

    explicit input_counter(int start) : value_(start) {}
    input_counter(input_counter&&) = default;
    input_counter& operator=(input_counter&&) = default;

    int operator*() const { return value_; }
    input_counter& operator++() {
        ++value_;
        return *this;
    }
    void operator++(int) { ++value_; }

private:
    int value_;
};

struct zero_terminator {
    friend bool operator==(int const* p, zero_terminator) { return *p == 0; }
};

auto sized_input_range(int start, std::ptrdiff_t count) {
    return std::ranges::subrange(std::counted_iterator(input_counter(start), count),
                                 std::default_sentinel);
}

using unsized_input_range = std::ranges::subrange<input_counter, std::unreachable_sentinel_t>;

struct position;
struct normal;

struct alignas(128) over_aligned {
    std::byte bytes[128];
};

template <class A, class B>
concept equality_comparable = requires(A const& a, B const& b) {
    a == b;
    a != b;
};

template <class Array, class R>
concept range_assignable =
    requires(Array& array, R&& range) { array.assign_range(std::forward<R>(range)); };

template <class Ref>
concept structurally_mutable = requires(Ref ref, std::vector<int>& range) {
    ref.resize(1);
    ref.resize(1, 0);
    ref.assign(1, 0);
    ref.assign_range(range);
    ref.fill(0);
    ref.clear();
};

template <class Ref>
concept extractable = requires(Ref ref) { ref.extract(); };

template <class Destination, class Source>
concept storage_assignable = requires(Destination& destination, Source&& source) {
    destination.assign_storage(std::forward<Source>(source));
};

template <class Array>
std::vector<std::byte> bytes_of(Array const& array) {
    auto const bytes = std::as_bytes(std::span(array.data(), array.size()));
    return {bytes.begin(), bytes.end()};
}

template <class Source>
concept view_deducible =
    requires(Source&& source) { bq::flexarray_view(std::forward<Source>(source)); };

template <class Source>
concept ref_deducible =
    requires(Source&& source) { bq::flexarray_ref(std::forward<Source>(source)); };

template <class Target, class Source>
concept castable =
    requires(Source&& source) { bq::flexarray_cast<Target>(std::forward<Source>(source)); };

auto cast_fails_with(bq::flexarray_cast_errc reason) {
    return [reason](bq::flexarray_cast_error const& error) { return error.reason() == reason; };
}

template <class T>
concept default_owner_supports = requires { typename bq::flexarray<T>; };

template <class T, class Allocator = bq::aligned_allocator<std::remove_cv_t<T>>>
concept owner_supports = requires { typename bq::flexarray<T, void, Allocator>; };

} // namespace

template <class T, bool Propagate>
struct bq::allocator_traits<resource_allocator<T, Propagate>>
    : std::allocator_traits<resource_allocator<T, Propagate>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 64;

    template <class U>
    static U* rebind_pointer(T* p) noexcept {
        return static_cast<U*>(static_cast<void*>(p));
    }
};

template <class T, template <class> class Pointer>
struct bq::allocator_traits<ticket_allocator<T, Pointer>>
    : std::allocator_traits<ticket_allocator<T, Pointer>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 32;

    template <class U>
    static Pointer<U> rebind_pointer(Pointer<T> const& p) noexcept {
        return {static_cast<U*>(static_cast<void*>(p.address)), p.ticket};
    }
};

BOOST_AUTO_TEST_SUITE(flexarray)

BOOST_AUTO_TEST_CASE(default_construction_is_empty_without_allocation) {
    counting_resource resource;
    bq::pmr::flexarray<int> array{bq::pmr::aligned_allocator<int>(&resource)};
    BOOST_TEST(array.empty());
    BOOST_TEST(array.size() == 0u);
    BOOST_TEST(array.data() == nullptr);
    BOOST_TEST(array.begin() == array.end());
    BOOST_TEST(array.get_allocator().resource() == &resource);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(size_construction_allocates_exact_extent_and_releases_it) {
    counting_resource resource;
    constexpr auto count = bq::test::heap_count<std::uint16_t>;
    {
        bq::pmr::flexarray<std::uint16_t> array(
            count, bq::pmr::aligned_allocator<std::uint16_t>(&resource));
        BOOST_TEST(array.size() == count);
        BOOST_TEST(!array.empty());
        BOOST_TEST(aligned_to(array.data(), block_alignment(count * 2)));
        BOOST_TEST(array.end() - array.begin() == std::ptrdiff_t{count});
        BOOST_TEST((resource.allocations == std::vector<resource_call>{block_call(count * 2)}));
    }
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{block_call(count * 2)}));
}

BOOST_AUTO_TEST_CASE(zero_size_construction_does_not_allocate) {
    counting_resource resource;
    bq::pmr::flexarray<int> array(0, bq::pmr::aligned_allocator<int>(&resource));
    BOOST_TEST(array.empty());
    BOOST_TEST(array.data() == nullptr);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(overflowing_size_throws_length_error_before_allocating) {
    counting_resource resource;
    bq::pmr::aligned_allocator<std::uint32_t> allocator(&resource);
    bq::pmr::flexarray<std::uint32_t> probe(allocator);
    BOOST_TEST(probe.max_size() <= std::numeric_limits<std::size_t>::max() / 4);
    BOOST_TEST(probe.max_size() >= std::numeric_limits<std::size_t>::max() / 8);
    BOOST_CHECK_THROW(bq::pmr::flexarray<std::uint32_t>(probe.max_size() + 1, allocator),
                      std::length_error);
    BOOST_CHECK_THROW(
        bq::pmr::flexarray<std::uint32_t>(std::numeric_limits<std::size_t>::max(), allocator),
        std::length_error);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(fill_construction_initializes_every_element) {
    bq::flexarray<int> array(3, 7);
    BOOST_TEST(array.size() == 3u);
    BOOST_TEST(array[0] == 7);
    BOOST_TEST(array[2] == 7);
    array[1] = 9;
    auto const& view = array;
    BOOST_TEST(view[1] == 9);
}

BOOST_AUTO_TEST_CASE(checked_access_and_ends) {
    bq::flexarray<int> array(3, 0);
    array[0] = 1;
    array[1] = 2;
    array[2] = 3;
    auto const& constant = array;
    BOOST_TEST(array.at(1) == 2);
    BOOST_TEST(constant.at(2) == 3);
    BOOST_CHECK_THROW(array.at(3), std::out_of_range);
    BOOST_CHECK_THROW(constant.at(3), std::out_of_range);
    BOOST_TEST(array.front() == 1);
    BOOST_TEST(constant.back() == 3);
    array.back() = 4;
    BOOST_TEST((std::vector<int>(array.rbegin(), array.rend()) == std::vector<int>{4, 2, 1}));
    BOOST_TEST(
        (std::vector<int>(constant.crbegin(), constant.crend()) == std::vector<int>{4, 2, 1}));
    BOOST_TEST((std::vector<int>(constant.cbegin(), constant.cend()) == std::vector<int>{1, 2, 4}));
}

BOOST_AUTO_TEST_CASE(size_construction_starts_lifetimes_without_initialization) {
    counting_default::constructions = 0;
    bq::flexarray<counting_default> array(4);
    BOOST_TEST(counting_default::constructions == 0);
    array[3].channels[2] = 9;
    array[3].weight = 0.5f;
    BOOST_TEST(array[3].channels[2] == 9);
    BOOST_TEST(array[3].weight == 0.5f);

    bq::flexarray<no_default> values(2);
    values[1] = no_default(5);
    BOOST_TEST(values[1].value == 5);
    bq::flexarray<no_default> filled(2, no_default(6));
    BOOST_TEST(filled[0].value == 6);
}

BOOST_AUTO_TEST_CASE(unsupported_element_types_and_allocators_are_rejected) {
    static_assert(owner_supports<int>);
    static_assert(owner_supports<counting_default>);
    static_assert(owner_supports<no_default>);
    static_assert(!owner_supports<std::string>);
    static_assert(!owner_supports<int const>);
    static_assert(!owner_supports<int volatile>);
    static_assert(!owner_supports<const_member>);
    static_assert(!owner_supports<reference_member>);
    static_assert(!owner_supports<copy_constructor_deleted>);
    static_assert(!owner_supports<nontrivial_destructor>);
    static_assert(!owner_supports<int, std::allocator<int>>);
    static_assert(!owner_supports<int, std::pmr::polymorphic_allocator<int>>);
    static_assert(!owner_supports<int, bq::aligned_allocator<long>>);
}

BOOST_AUTO_TEST_CASE(copy_construction_copies_elements_with_copy_selected_allocator) {
    counting_resource source_resource;
    counting_resource default_resource;
    bq::pmr::flexarray<int> source(heap_ints, 4, pmr_allocator<int>(&source_resource));
    source[heap_ints - 1] = 5;

    default_resource_scope scope(&default_resource);
    bq::pmr::flexarray<int> copy(source);
    BOOST_TEST(copy.get_allocator().resource() == &default_resource);
    auto expected = std::vector<int>(heap_ints, 4);
    expected.back() = 5;
    BOOST_TEST((elements(copy) == expected));
    BOOST_TEST(copy.data() != source.data());
    copy[0] = 1;
    BOOST_TEST(source[0] == 4);
    BOOST_TEST(
        (default_resource.allocations == std::vector<resource_call>{block_call(heap_int_bytes)}));

    bq::pmr::flexarray<int> const empty{pmr_allocator<int>(&source_resource)};
    bq::pmr::flexarray<int> empty_copy(empty);
    BOOST_TEST(empty_copy.empty());
    BOOST_TEST(default_resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(move_construction_transfers_allocation_and_empties_source) {
    counting_resource resource;
    bq::pmr::flexarray<int> source(heap_ints, 4, pmr_allocator<int>(&resource));
    int const* address = source.data();

    bq::pmr::flexarray<int> moved(std::move(source));
    static_assert(std::is_nothrow_move_constructible_v<bq::pmr::flexarray<int>>);
    BOOST_TEST(moved.data() == address);
    BOOST_TEST((elements(moved) == std::vector<int>(heap_ints, 4)));
    BOOST_TEST(moved.get_allocator().resource() == &resource);
    BOOST_TEST(source.empty());
    BOOST_TEST(source.data() == nullptr);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE(allocator_extended_move_transfers_only_to_equal_allocator) {
    counting_resource resource;
    counting_resource other_resource;
    bq::pmr::flexarray<int> source(heap_ints, 4, pmr_allocator<int>(&resource));
    int const* address = source.data();

    bq::pmr::flexarray<int> transferred(std::move(source), pmr_allocator<int>(&resource));
    BOOST_TEST(transferred.data() == address);
    BOOST_TEST(source.empty());
    BOOST_TEST(resource.allocations.size() == 1u);

    bq::pmr::flexarray<int> copied(std::move(transferred), pmr_allocator<int>(&other_resource));
    BOOST_TEST(copied.get_allocator().resource() == &other_resource);
    BOOST_TEST((elements(copied) == std::vector<int>(heap_ints, 4)));
    BOOST_TEST(
        (other_resource.allocations == std::vector<resource_call>{block_call(heap_int_bytes)}));
    BOOST_TEST(transferred.size() <= heap_ints);
}

BOOST_AUTO_TEST_CASE(failed_copying_move_leaves_source_unchanged) {
    counting_resource resource;
    switchable_resource failing{true};
    bq::pmr::flexarray<int> source(heap_ints, 4, pmr_allocator<int>(&resource));
    int const* address = source.data();

    BOOST_CHECK_THROW(bq::pmr::flexarray<int>(std::move(source), pmr_allocator<int>(&failing)),
                      std::bad_alloc);
    BOOST_TEST(source.data() == address);
    BOOST_TEST((elements(source) == std::vector<int>(heap_ints, 4)));
}

BOOST_AUTO_TEST_CASE(copy_assignment_keeps_non_propagating_destination_allocator) {
    counting_resource source_resource;
    counting_resource target_resource;
    bq::pmr::flexarray<int> source(heap_ints + 1, 4, pmr_allocator<int>(&source_resource));
    bq::pmr::flexarray<int> same_size(heap_ints + 1, 0, pmr_allocator<int>(&target_resource));
    int const* address = same_size.data();

    same_size = source;
    BOOST_TEST(same_size.get_allocator().resource() == &target_resource);
    BOOST_TEST((elements(same_size) == std::vector<int>(heap_ints + 1, 4)));
    BOOST_TEST(same_size.data() == address);
    BOOST_TEST(target_resource.allocations.size() == 1u);

    bq::pmr::flexarray<int> resized(heap_ints, 0, pmr_allocator<int>(&target_resource));
    resized = source;
    BOOST_TEST((elements(resized) == std::vector<int>(heap_ints + 1, 4)));
    BOOST_TEST((target_resource.allocations.back() == block_call(heap_int_bytes + sizeof(int))));
    BOOST_TEST(
        (target_resource.deallocations == std::vector<resource_call>{block_call(heap_int_bytes)}));

    auto& self = resized;
    resized = self;
    BOOST_TEST((elements(resized) == std::vector<int>(heap_ints + 1, 4)));
    BOOST_TEST(source_resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(copy_assignment_propagates_allocator_when_traits_ask) {
    counting_resource source_resource;
    counting_resource target_resource;
    using array = bq::flexarray<int, void, propagating_allocator<int>>;
    array source(heap_ints, 4, propagating_allocator<int>(source_resource));
    array target(heap_ints, 0, propagating_allocator<int>(target_resource));

    target = source;
    BOOST_TEST(target.get_allocator().resource() == &source_resource);
    BOOST_TEST((elements(target) == std::vector<int>(heap_ints, 4)));
    BOOST_TEST(target.data() != source.data());
    BOOST_TEST((target_resource.deallocations == std::vector<resource_call>{{heap_int_bytes, 64}}));
    BOOST_TEST(source_resource.allocations.size() == 2u);
}

BOOST_AUTO_TEST_CASE(move_assignment_transfers_or_copies_by_allocator_compatibility) {
    counting_resource resource;
    counting_resource other_resource;
    bq::pmr::flexarray<int> source(heap_ints + 1, 4, pmr_allocator<int>(&resource));
    int const* address = source.data();

    bq::pmr::flexarray<int> equal(heap_ints, 0, pmr_allocator<int>(&resource));
    equal = std::move(source);
    BOOST_TEST(equal.data() == address);
    BOOST_TEST(source.empty());
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{block_call(heap_int_bytes)}));

    bq::pmr::flexarray<int> unequal{pmr_allocator<int>(&other_resource)};
    unequal = std::move(equal);
    BOOST_TEST(unequal.get_allocator().resource() == &other_resource);
    BOOST_TEST((elements(unequal) == std::vector<int>(heap_ints + 1, 4)));
    BOOST_TEST((other_resource.allocations ==
                std::vector<resource_call>{block_call(heap_int_bytes + sizeof(int))}));

    auto& self = unequal;
    unequal = std::move(self);
    BOOST_TEST(unequal.size() <= heap_ints + 1);
}

BOOST_AUTO_TEST_CASE(move_assignment_propagates_allocator_when_traits_ask) {
    counting_resource source_resource;
    counting_resource target_resource;
    using array = bq::flexarray<int, void, propagating_allocator<int>>;
    array source(heap_ints, 4, propagating_allocator<int>(source_resource));
    int const* address = source.data();
    array target(heap_ints, 0, propagating_allocator<int>(target_resource));

    target = std::move(source);
    BOOST_TEST(target.get_allocator().resource() == &source_resource);
    BOOST_TEST(target.data() == address);
    BOOST_TEST(source.empty());
    BOOST_TEST((target_resource.deallocations == std::vector<resource_call>{{heap_int_bytes, 64}}));
    BOOST_TEST(source_resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(stateless_move_assignment_transfers_allocation) {
    static_assert(std::is_nothrow_move_assignable_v<bq::flexarray<int>>);
    bq::flexarray<int> source(heap_ints, 4);
    int const* address = source.data();
    bq::flexarray<int> target(5);
    target = std::move(source);
    BOOST_TEST(target.data() == address);
    BOOST_TEST(source.empty());
}

BOOST_AUTO_TEST_CASE(failed_copying_move_assignment_leaves_both_owners_unchanged) {
    counting_resource resource;
    switchable_resource failing{true};
    bq::pmr::flexarray<int> source(heap_ints, 4, pmr_allocator<int>(&resource));
    int const* address = source.data();
    bq::pmr::flexarray<int> target{pmr_allocator<int>(&failing)};

    BOOST_CHECK_THROW(target = std::move(source), std::bad_alloc);
    BOOST_TEST(target.empty());
    BOOST_TEST(source.data() == address);
    BOOST_TEST((elements(source) == std::vector<int>(heap_ints, 4)));
}

BOOST_AUTO_TEST_CASE(resize_preserves_common_prefix) {
    counting_resource resource;
    bq::pmr::flexarray<int> array(std::from_range, counting_from(1, heap_ints),
                                  pmr_allocator<int>(&resource));
    int const* address = array.data();

    array.resize(heap_ints);
    BOOST_TEST(array.data() == address);
    BOOST_TEST(resource.allocations.size() == 1u);

    array.resize(heap_ints + 2);
    BOOST_TEST(array.size() == heap_ints + 2);
    BOOST_TEST((std::vector<int>(array.begin(), array.begin() + heap_ints) ==
                counting_from(1, heap_ints)));
    array[heap_ints + 1] = 6;
    BOOST_TEST(array[heap_ints + 1] == 6);

    array.resize(2);
    BOOST_TEST((elements(array) == std::vector<int>{1, 2}));

    array.resize(0);
    BOOST_TEST(array.empty());
    BOOST_TEST(array.data() == nullptr);
    BOOST_TEST(resource.live() == 0u);
    BOOST_TEST((resource.allocations == resource.deallocations));
}

BOOST_AUTO_TEST_CASE(growth_starts_lifetimes_without_initialization) {
    counting_default::constructions = 0;
    bq::flexarray<counting_default> array(1);
    array[0].weight = 2;
    array.resize(3);
    BOOST_TEST(counting_default::constructions == 0);
    BOOST_TEST(array[0].weight == 2);
    array[2].channels[1] = 7;
    BOOST_TEST(array[2].channels[1] == 7);
}

BOOST_AUTO_TEST_CASE(partially_initialized_scalars_survive_resize_and_copy) {
    bq::flexarray<int> array(4);
    array[0] = 1;
    array[2] = 3;

    array.resize(8);
    BOOST_TEST(array[0] == 1);
    BOOST_TEST(array[2] == 3);

    array.resize(3);
    BOOST_TEST(array[0] == 1);
    BOOST_TEST(array[2] == 3);

    bq::flexarray<int> copy(array);
    BOOST_TEST(copy[0] == 1);
    BOOST_TEST(copy[2] == 3);

    bq::flexarray<int> same_size(3, 0);
    same_size = array;
    BOOST_TEST(same_size[0] == 1);
    BOOST_TEST(same_size[2] == 3);

    bq::flexarray<int> resized(1, 0);
    resized = array;
    BOOST_TEST(resized.size() == 3u);
    BOOST_TEST(resized[0] == 1);
    BOOST_TEST(resized[2] == 3);

    bq::flexarray<int> grown;
    grown.resize(2);
    grown[1] = 2;
    BOOST_TEST(grown[1] == 2);
}

BOOST_AUTO_TEST_CASE(partially_initialized_members_survive_resize_and_copy) {
    bq::flexarray<counting_default> array(2);
    array[0].weight = 2;
    array[1].channels[1] = 7;

    array.resize(4);
    BOOST_TEST(array[0].weight == 2);
    BOOST_TEST(array[1].channels[1] == 7);

    array.resize(2);
    bq::flexarray<counting_default> copy(array);
    BOOST_TEST(copy[0].weight == 2);
    BOOST_TEST(copy[1].channels[1] == 7);

    bq::flexarray<counting_default> assigned(5);
    assigned = array;
    BOOST_TEST(assigned.size() == 2u);
    BOOST_TEST(assigned[0].weight == 2);
    BOOST_TEST(assigned[1].channels[1] == 7);
}

BOOST_AUTO_TEST_CASE(fill_operations_initialize_requested_elements) {
    counting_resource resource;
    bq::pmr::flexarray<int> array(3, 1, pmr_allocator<int>(&resource));
    int const* address = array.data();

    array.assign(3, 9);
    BOOST_TEST((elements(array) == std::vector<int>{9, 9, 9}));
    BOOST_TEST(array.data() == address);

    array.resize(5, 2);
    BOOST_TEST((elements(array) == std::vector<int>{9, 9, 9, 2, 2}));
    array.resize(4, 7);
    BOOST_TEST((elements(array) == std::vector<int>{9, 9, 9, 2}));

    array.fill(6);
    BOOST_TEST((elements(array) == std::vector<int>{6, 6, 6, 6}));

    array.assign(2, 3);
    BOOST_TEST((elements(array) == std::vector<int>{3, 3}));
}

BOOST_AUTO_TEST_CASE(overflowing_counts_leave_owners_unchanged) {
    counting_resource resource;
    bq::pmr::flexarray<int> filled(heap_ints, 5, pmr_allocator<int>(&resource));
    bq::pmr::flexarray<int> empty{pmr_allocator<int>(&resource)};
    int const* address = filled.data();
    auto const too_many = filled.max_size() + 1;

    for (auto* array : {&filled, &empty}) {
        BOOST_CHECK_THROW(array->resize(too_many), std::length_error);
        BOOST_CHECK_THROW(array->resize(too_many, 1), std::length_error);
        BOOST_CHECK_THROW(array->assign(too_many, 1), std::length_error);
        BOOST_CHECK_THROW(array->assign(std::numeric_limits<std::size_t>::max(), 1),
                          std::length_error);
    }
    BOOST_TEST(filled.data() == address);
    BOOST_TEST((elements(filled) == std::vector<int>(heap_ints, 5)));
    BOOST_TEST(empty.empty());
    BOOST_TEST(resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(clear_releases_storage) {
    counting_resource resource;
    bq::pmr::flexarray<int> array(3, 1, pmr_allocator<int>(&resource));
    array.clear();
    BOOST_TEST(array.empty());
    BOOST_TEST(array.data() == nullptr);
    BOOST_TEST(resource.live() == 0u);
    BOOST_TEST(array.get_allocator().resource() == &resource);
}

BOOST_AUTO_TEST_CASE(swap_exchanges_storage_and_propagating_allocators) {
    counting_resource resource;
    bq::pmr::flexarray<int> a(heap_ints, 1, pmr_allocator<int>(&resource));
    bq::pmr::flexarray<int> b(heap_ints + 1, 2, pmr_allocator<int>(&resource));
    int const* a_address = a.data();
    a.swap(b);
    BOOST_TEST((elements(a) == std::vector<int>(heap_ints + 1, 2)));
    BOOST_TEST(b.data() == a_address);
    swap(a, b);
    BOOST_TEST((elements(a) == std::vector<int>(heap_ints, 1)));
    static_assert(std::is_nothrow_swappable_v<bq::pmr::flexarray<int>>);
    static_assert(!std::allocator_traits<pmr_allocator<int>>::is_always_equal::value);
    static_assert(!std::allocator_traits<pmr_allocator<int>>::propagate_on_container_swap::value);
    BOOST_TEST(resource.allocations.size() == 2u);

    counting_resource left_resource;
    counting_resource right_resource;
    using array = bq::flexarray<int, void, propagating_allocator<int>>;
    array left(1, 1, propagating_allocator<int>(left_resource));
    array right(2, 2, propagating_allocator<int>(right_resource));
    left.swap(right);
    BOOST_TEST(left.get_allocator().resource() == &right_resource);
    BOOST_TEST((elements(left) == std::vector<int>{2, 2}));
    BOOST_TEST(right.get_allocator().resource() == &left_resource);
    static_assert(
        std::allocator_traits<propagating_allocator<int>>::propagate_on_container_swap::value);
    static_assert(std::is_nothrow_swappable_v<array>);
}

BOOST_AUTO_TEST_CASE(range_construction_accepts_sized_and_forward_ranges) {
    static_assert(std::ranges::input_range<decltype(sized_input_range(0, 1))>);
    static_assert(!std::ranges::forward_range<decltype(sized_input_range(0, 1))>);
    bq::flexarray<int> from_input(std::from_range, sized_input_range(5, 3));
    BOOST_TEST((elements(from_input) == std::vector<int>{5, 6, 7}));

    int const terminated[] = {3, 1, 4, 0};
    auto unsized_contiguous = std::ranges::subrange(terminated + 0, zero_terminator{});
    static_assert(std::ranges::contiguous_range<decltype(unsized_contiguous)>);
    static_assert(!std::ranges::sized_range<decltype(unsized_contiguous)>);
    bq::flexarray<int> from_contiguous(std::from_range, unsized_contiguous);
    BOOST_TEST((elements(from_contiguous) == std::vector<int>{3, 1, 4}));

    counting_resource resource;
    auto const numbers = counting_from(1, heap_ints);
    std::vector<short> const shorts(numbers.begin(), numbers.end());
    bq::pmr::flexarray<int> converted(std::from_range, shorts, pmr_allocator<int>(&resource));
    BOOST_TEST((elements(converted) == numbers));
    BOOST_TEST((resource.allocations == std::vector<resource_call>{block_call(heap_int_bytes)}));

    bq::flexarray<int> empty(std::from_range, std::vector<int>{});
    BOOST_TEST(empty.data() == nullptr);

    static_assert(
        !std::constructible_from<bq::flexarray<int>, std::from_range_t, unsized_input_range>);
    static_assert(
        !std::constructible_from<bq::flexarray<int>, std::from_range_t, std::vector<std::string>>);
}

BOOST_AUTO_TEST_CASE(assign_range_replaces_contents_with_checked_count) {
    counting_resource resource;
    bq::pmr::flexarray<int> array(2, 0, pmr_allocator<int>(&resource));
    int const* address = array.data();

    array.assign_range(std::vector<int>{4, 5});
    BOOST_TEST((elements(array) == std::vector<int>{4, 5}));
    BOOST_TEST(array.data() == address);

    array.assign_range(sized_input_range(1, 3));
    BOOST_TEST((elements(array) == std::vector<int>{1, 2, 3}));

    auto const too_many = std::views::repeat(0, array.max_size() + 1);
    BOOST_CHECK_THROW(array.assign_range(too_many), std::length_error);
    BOOST_TEST((elements(array) == std::vector<int>{1, 2, 3}));

    auto const throwing = std::views::iota(0, 4) | std::views::transform([](int i) {
                              if (i == 2) {
                                  throw std::runtime_error("range failure");
                              }
                              return i;
                          });
    auto const live = resource.live();
    BOOST_CHECK_THROW(array.assign_range(throwing), std::runtime_error);
    BOOST_TEST((elements(array) == std::vector<int>{1, 2, 3}));
    BOOST_TEST(resource.live() == live);

    auto const same_size_throwing = std::views::iota(0, 3) | std::views::transform([](int i) {
                                        if (i == 2) {
                                            throw std::runtime_error("range failure");
                                        }
                                        return i;
                                    });
    int const* same_size_address = array.data();
    auto const allocations = resource.allocations.size();
    BOOST_CHECK_THROW(array.assign_range(same_size_throwing), std::runtime_error);
    BOOST_TEST(array.size() == 3u);
    BOOST_TEST(array.data() == same_size_address);
    BOOST_TEST(resource.allocations.size() == allocations);

    array.assign_range(std::vector<int>{});
    BOOST_TEST(array.data() == nullptr);
}

BOOST_AUTO_TEST_CASE(matching_span_assignment_reuses_storage_and_allows_aliasing) {
    counting_resource resource;
    constexpr std::size_t count = heap_ints + 1;
    bq::pmr::flexarray<int> array(count, 0, pmr_allocator<int>(&resource));
    int const* address = array.data();
    auto const values = counting_from(1, count);

    array.assign_range(std::span(values));
    BOOST_TEST((elements(array) == values));
    BOOST_TEST(array.data() == address);
    BOOST_TEST(resource.allocations.size() == 1u);

    array.assign_range(std::span<int, count>(array.data(), count));
    BOOST_TEST((elements(array) == values));
    BOOST_TEST(array.data() == address);

    array.assign_range(std::span<int const>(array.data() + 1, count - 1));
    BOOST_TEST((elements(array) == counting_from(2, count - 1)));
    BOOST_TEST((resource.allocations.back() == block_call(heap_int_bytes)));
    BOOST_TEST((resource.deallocations ==
                std::vector<resource_call>{block_call(heap_int_bytes + sizeof(int))}));
    BOOST_TEST(array.get_allocator().resource() == &resource);

    array.assign_range(std::span<int const, 2>(array.data(), 2));
    BOOST_TEST((elements(array) == counting_from(2, 2)));

    auto const allocations = resource.allocations.size();
    array.assign_range(std::span(array).first(0));
    BOOST_TEST(array.empty());
    BOOST_TEST(array.data() == nullptr);
    array.assign_range(std::span<int const, 0>());
    BOOST_TEST(array.empty());
    BOOST_TEST(resource.allocations.size() == allocations);
}

BOOST_AUTO_TEST_CASE(matching_span_assignment_through_a_ref_updates_the_owner) {
    counting_resource resource;
    bq::pmr::flexarray<float> owner(3, 1.5f, pmr_allocator<float>(&resource));
    owner[2] = 2.5f;
    bq::pmr::flexarray_ref<float> ref(owner);

    ref.assign_range(std::span(owner).last(2));
    BOOST_TEST((elements(owner) == std::vector<float>{1.5f, 2.5f}));
    BOOST_TEST(ref.data() == owner.data());
    ref.assign_range(std::span<float const>(ref.data(), 2));
    BOOST_TEST((elements(owner) == std::vector<float>{1.5f, 2.5f}));
    BOOST_TEST(owner.get_allocator().resource() == &resource);
}

BOOST_AUTO_TEST_CASE(byte_representations_are_assigned_through_explicit_byte_spans) {
    std::array<std::int16_t, 3> const values{1, -2, 3};
    bq::flexarray<std::byte, position> bytes;
    bytes.assign_range(std::as_bytes(std::span(values)));
    BOOST_TEST(bytes.size() == sizeof(values));
    BOOST_TEST(std::memcmp(bytes.data(), values.data(), sizeof(values)) == 0);

    bytes.assign_range(std::span(bytes).subspan(2));
    BOOST_TEST(bytes.size() == 4u);
    BOOST_TEST(std::memcmp(bytes.data(), values.data() + 1, 4) == 0);
    static_assert(!range_assignable<bq::flexarray<std::byte>, std::span<std::int16_t const>>);
}

BOOST_AUTO_TEST_CASE(other_spans_keep_element_wise_conversion) {
    std::array<short, 3> const shorts{1, 2, 3};
    bq::flexarray<int> array;
    array.assign_range(std::span(shorts));
    BOOST_TEST((elements(array) == std::vector<int>{1, 2, 3}));

    int volatile sources[2] = {7, 8};
    array.assign_range(std::span(sources));
    BOOST_TEST((elements(array) == std::vector<int>{7, 8}));
}

BOOST_AUTO_TEST_CASE(failed_span_assignment_leaves_the_owner_unchanged) {
    alignas(64) std::byte buffer[128];
    std::pmr::monotonic_buffer_resource limited(buffer, sizeof(buffer),
                                                std::pmr::null_memory_resource());
    bq::pmr::flexarray<int> owner(3, 4, pmr_allocator<int>(&limited));
    int const* address = owner.data();
    std::vector<int> const large(100, 1);

    BOOST_CHECK_THROW(owner.assign_range(std::span(large)), std::bad_alloc);
    BOOST_CHECK_THROW(bq::pmr::flexarray_ref<int>(owner).assign_range(std::span(large)),
                      std::bad_alloc);
    BOOST_TEST(owner.data() == address);
    BOOST_TEST((elements(owner) == std::vector<int>{4, 4, 4}));
}

BOOST_AUTO_TEST_CASE(assign_storage_copies_the_representation_of_any_owner) {
    counting_resource resource;
    constexpr auto shorts = bq::test::heap_count<std::int16_t> + 1;
    bq::pmr::flexarray<std::byte, position> bytes(shorts * sizeof(std::int16_t),
                                                  pmr_allocator<std::byte>(&resource));
    std::byte const* address = bytes.data();
    bq::flexarray<std::int16_t, normal> const values(shorts, std::int16_t{-3});

    bytes.assign_storage(values);
    BOOST_TEST((bytes_of(bytes) == bytes_of(values)));
    BOOST_TEST(bytes.data() == address);
    BOOST_TEST(bytes.get_allocator().resource() == &resource);
    BOOST_TEST(resource.allocations.size() == 1u);

    constexpr auto doubles = bq::test::heap_count<double>;
    bq::flexarray<double> const wider(doubles, 0.5);
    bytes.assign_storage(wider);
    BOOST_TEST((bytes_of(bytes) == bytes_of(wider)));
    BOOST_TEST((resource.allocations.back() == block_call(doubles * sizeof(double))));

    bq::flexarray<int> movable(1, 9);
    bytes.assign_storage(std::move(std::as_const(movable)));
    BOOST_TEST((bytes_of(bytes) == bytes_of(movable)));
    BOOST_TEST((elements(movable) == std::vector<int>{9}));
    BOOST_TEST(bytes.get_allocator().resource() == &resource);

    bytes.assign_storage(bq::flexarray<int>());
    BOOST_TEST(bytes.empty());
}

BOOST_AUTO_TEST_CASE(assign_storage_copies_follow_copy_assignment_propagation) {
    counting_resource source_resource;
    counting_resource target_resource;
    bq::pmr::flexarray<int> pmr_source(heap_ints, 4, pmr_allocator<int>(&source_resource));
    bq::pmr::flexarray<std::byte> pmr_target(heap_int_bytes,
                                             pmr_allocator<std::byte>(&target_resource));
    pmr_target.assign_storage(pmr_source);
    BOOST_TEST(pmr_target.get_allocator().resource() == &target_resource);
    BOOST_TEST((bytes_of(pmr_target) == bytes_of(pmr_source)));

    using propagating_bytes = bq::flexarray<std::byte, void, propagating_allocator<std::byte>>;
    using propagating_ints = bq::flexarray<int, void, propagating_allocator<int>>;
    propagating_ints source(heap_ints, 4, propagating_allocator<int>(source_resource));
    propagating_bytes target(heap_int_bytes, propagating_allocator<std::byte>(target_resource));
    target.assign_storage(source);
    BOOST_TEST(target.get_allocator().resource() == &source_resource);
    BOOST_TEST((bytes_of(target) == bytes_of(source)));
    BOOST_TEST((target_resource.deallocations.back() == resource_call{heap_int_bytes, 64}));
    BOOST_TEST((elements(source) == std::vector<int>(heap_ints, 4)));
}

BOOST_AUTO_TEST_CASE(assign_storage_transfers_compatible_allocations) {
    counting_resource resource;
    bq::pmr::flexarray<int, normal> source(heap_ints, 4, pmr_allocator<int>(&resource));
    auto const* address = static_cast<void const*>(source.data());
    bq::pmr::flexarray<std::byte, position> bytes(heap_bytes, pmr_allocator<std::byte>(&resource));
    bq::pmr::flexarray_ref<std::byte, position> bytes_ref(bytes);
    bq::pmr::flexarray_ref<int, normal> source_ref(source);
    auto const allocations = resource.allocations.size();

    bytes.assign_storage(std::move(source));
    BOOST_TEST(static_cast<void const*>(bytes.data()) == address);
    BOOST_TEST(bytes.size() == heap_int_bytes);
    BOOST_TEST(source.empty());
    BOOST_TEST(resource.allocations.size() == allocations);
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{block_call(heap_bytes)}));
    BOOST_TEST(bytes_ref.data() == bytes.data());
    BOOST_TEST(bytes_ref.size() == bytes.size());
    BOOST_TEST(source_ref.empty());

    using propagating_bytes = bq::flexarray<std::byte, void, propagating_allocator<std::byte>>;
    using propagating_ints = bq::flexarray<int, void, propagating_allocator<int>>;
    counting_resource source_resource;
    counting_resource target_resource;
    propagating_ints propagating(heap_ints, 4, propagating_allocator<int>(source_resource));
    address = propagating.data();
    propagating_bytes target{propagating_allocator<std::byte>(target_resource)};
    target.assign_storage(std::move(propagating));
    BOOST_TEST(static_cast<void const*>(target.data()) == address);
    BOOST_TEST(target.get_allocator().resource() == &source_resource);
    BOOST_TEST(propagating.empty());

    bq::flexarray<int> stateless(heap_ints, 4);
    address = stateless.data();
    bq::flexarray<std::byte> stateless_bytes;
    stateless_bytes.assign_storage(std::move(stateless));
    BOOST_TEST(static_cast<void const*>(stateless_bytes.data()) == address);
}

BOOST_AUTO_TEST_CASE(assign_storage_copies_moved_owners_it_cannot_transfer) {
    counting_resource source_resource;
    counting_resource target_resource;
    bq::pmr::flexarray<int> unequal(heap_ints, 4, pmr_allocator<int>(&source_resource));
    bq::pmr::flexarray<std::byte> bytes{pmr_allocator<std::byte>(&target_resource)};
    bytes.assign_storage(std::move(unequal));
    BOOST_TEST(bytes.get_allocator().resource() == &target_resource);
    BOOST_TEST(bytes.size() == heap_int_bytes);
    BOOST_TEST(static_cast<void const*>(bytes.data()) != static_cast<void const*>(unequal.data()));
    BOOST_TEST(source_resource.live() == 1u);

    bq::flexarray<std::int16_t> incompatible(3, std::int16_t{5});
    bytes.assign_storage(std::move(incompatible));
    BOOST_TEST(bytes.size() == 3 * sizeof(std::int16_t));
    BOOST_TEST(bytes.get_allocator().resource() == &target_resource);
}

BOOST_AUTO_TEST_CASE(assign_storage_to_itself_changes_nothing) {
    counting_resource resource;
    bq::pmr::flexarray<std::byte> bytes(heap_bytes, std::byte{7},
                                        pmr_allocator<std::byte>(&resource));
    std::byte const* address = bytes.data();
    auto& self = bytes;
    bytes.assign_storage(self);
    bytes.assign_storage(std::move(self));
    BOOST_TEST(bytes.data() == address);
    BOOST_TEST((bytes_of(bytes) == std::vector<std::byte>(heap_bytes, std::byte{7})));
    BOOST_TEST(resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(failed_assign_storage_leaves_both_owners_unchanged) {
    switchable_resource failing;
    bq::pmr::flexarray<std::byte> bytes(heap_bytes, std::byte{1},
                                        pmr_allocator<std::byte>(&failing));
    std::byte const* address = bytes.data();
    counting_resource resource;
    bq::pmr::flexarray<int> source(heap_ints + 1, 4, pmr_allocator<int>(&resource));
    int const* source_address = source.data();
    failing.failing = true;

    BOOST_CHECK_THROW(bytes.assign_storage(source), std::bad_alloc);
    BOOST_CHECK_THROW(bytes.assign_storage(std::move(source)), std::bad_alloc);
    BOOST_CHECK_THROW(bytes.assign_storage(bq::flexarray<int>(heap_ints + 1, 2)), std::bad_alloc);
    BOOST_TEST(bytes.data() == address);
    BOOST_TEST((bytes_of(bytes) == std::vector<std::byte>(heap_bytes, std::byte{1})));
    BOOST_TEST(bytes.get_allocator().resource() == &failing);
    BOOST_TEST(source.data() == source_address);
    BOOST_TEST((elements(source) == std::vector<int>(heap_ints + 1, 4)));
}

BOOST_AUTO_TEST_CASE(failed_propagating_assign_storage_keeps_the_destination_allocator) {
    struct switchable_counting_resource : counting_resource {
        bool failing = false;

        void* do_allocate(std::size_t bytes, std::size_t alignment) override {
            if (failing) {
                throw std::bad_alloc();
            }
            return std::pmr::new_delete_resource()->allocate(bytes, alignment);
        }
    };
    counting_resource target_resource;
    switchable_counting_resource source_resource;
    using propagating_bytes = bq::flexarray<std::byte, void, propagating_allocator<std::byte>>;
    propagating_bytes target(heap_bytes, std::byte{1},
                             propagating_allocator<std::byte>(target_resource));
    std::byte const* address = target.data();
    bq::flexarray<std::int16_t, void, propagating_allocator<std::int16_t>> source(
        bq::test::heap_count<std::int16_t> + 1, std::int16_t{3},
        propagating_allocator<std::int16_t>(source_resource));
    source_resource.failing = true;

    BOOST_CHECK_THROW(target.assign_storage(source), std::bad_alloc);
    BOOST_TEST(target.data() == address);
    BOOST_TEST((bytes_of(target) == std::vector<std::byte>(heap_bytes, std::byte{1})));
    BOOST_TEST(target.get_allocator().resource() == &target_resource);
    BOOST_TEST((elements(source) == std::vector<std::int16_t>(
                                        bq::test::heap_count<std::int16_t> + 1, std::int16_t{3})));
    source_resource.failing = false;
}

BOOST_AUTO_TEST_CASE(assign_storage_is_a_byte_owner_operation_on_owners) {
    using bytes = bq::flexarray<std::byte, position>;
    static_assert(storage_assignable<bytes, bq::flexarray<int, normal> const&>);
    static_assert(storage_assignable<bytes, bq::pmr::flexarray<float>>);
    static_assert(!storage_assignable<bq::flexarray<int>, bq::flexarray<int> const&>);
    static_assert(!storage_assignable<bytes const, bq::flexarray<int>>);
    static_assert(!storage_assignable<bytes, bq::flexarray_ref<int>>);
    static_assert(!storage_assignable<bytes, bq::flexarray_view<int const>>);
    static_assert(!storage_assignable<bytes, std::span<std::byte const>>);
    static_assert(!storage_assignable<bq::flexarray_ref<std::byte>, bq::flexarray<int>>);

    using pmr_bytes = bq::pmr::flexarray<std::byte>;
    using propagating_bytes = bq::flexarray<std::byte, void, propagating_allocator<std::byte>>;
    static_assert(noexcept(std::declval<bytes&>().assign_storage(bq::flexarray<int>())));
    static_assert(noexcept(std::declval<propagating_bytes&>().assign_storage(
        bq::flexarray<int, void, propagating_allocator<int>>(
            std::declval<propagating_allocator<int>>()))));
    static_assert(!noexcept(std::declval<pmr_bytes&>().assign_storage(bq::pmr::flexarray<int>())));
    static_assert(!noexcept(std::declval<bytes&>().assign_storage(bq::pmr::flexarray<int>())));
    static_assert(!noexcept(
        std::declval<bytes&>().assign_storage(std::declval<bq::flexarray<int> const&>())));
}

BOOST_AUTO_TEST_CASE(same_tag_owners_compare_elementwise_across_types_and_allocators) {
    counting_resource resource;
    bq::flexarray<int, position> ints(std::from_range, std::vector<int>{1, 2});
    bq::pmr::flexarray<long, position> longs(std::from_range, std::vector<long>{1, 2},
                                             pmr_allocator<long>(&resource));
    BOOST_TEST((ints == longs));
    BOOST_TEST((longs == ints));
    longs[1] = 3;
    BOOST_TEST((ints != longs));
    BOOST_TEST((ints != bq::flexarray<int, position>(1, 1)));
    BOOST_TEST((bq::flexarray<int>() == bq::pmr::flexarray<int>()));

    static_assert(equality_comparable<bq::flexarray<int, position>, bq::flexarray<int, position>>);
    static_assert(!equality_comparable<bq::flexarray<int, position>, bq::flexarray<int, normal>>);
    static_assert(!equality_comparable<bq::flexarray<int, position>, bq::flexarray<int>>);
    static_assert(!equality_comparable<bq::flexarray<int>, bq::flexarray<no_default>>);
    static_assert(!equality_comparable<bq::flexarray<int>, std::vector<int>>);
}

BOOST_AUTO_TEST_CASE(range_construction_cannot_bypass_tags) {
    bq::flexarray<int> untagged(2, 1);
    bq::flexarray<int, position> tagged(std::from_range, untagged);
    BOOST_TEST((elements(tagged) == std::vector<int>{1, 1}));
    bq::flexarray<int, position> same_tag(std::from_range, bq::pmr::flexarray<int, position>(1, 2));
    BOOST_TEST((elements(same_tag) == std::vector<int>{2}));

    using positions = bq::flexarray<int, position>;
    using normals = bq::flexarray<int, normal>;
    static_assert(!std::constructible_from<positions, std::from_range_t, normals&>);
    static_assert(!std::constructible_from<bq::flexarray<int>, std::from_range_t, normals&>);
    static_assert(!std::constructible_from<positions, normals const&>);
    static_assert(!std::constructible_from<positions, normals&&>);
    static_assert(!std::convertible_to<normals, positions>);
    static_assert(!std::is_assignable_v<positions&, normals const&>);
    static_assert(!std::is_assignable_v<positions&, bq::flexarray<int> const&>);

    positions assigned;
    assigned.assign_range(untagged);
    BOOST_TEST((elements(assigned) == std::vector<int>{1, 1}));
    static_assert(range_assignable<positions, bq::flexarray<int>&>);
    static_assert(!range_assignable<positions, normals&>);
}

BOOST_AUTO_TEST_CASE(owners_refs_and_views_report_byte_sizes_and_check_indexes) {
    bq::flexarray<std::uint32_t> owner(3, 7);
    bq::flexarray_ref<std::uint32_t> ref = owner;
    bq::flexarray_view<std::uint32_t> view = owner;
    BOOST_TEST(owner.size_bytes() == 12u);
    BOOST_TEST(std::as_const(owner).size_bytes() == 12u);
    BOOST_TEST(ref.size_bytes() == 12u);
    BOOST_TEST(view.size_bytes() == 12u);
    BOOST_TEST(bq::flexarray<std::uint32_t>().size_bytes() == 0u);
    static_assert(noexcept(owner.size_bytes()) && noexcept(ref.size_bytes()));

    auto halves = bq::flexarray_cast<bq::flexarray_ref<std::uint16_t const>>(owner);
    BOOST_TEST(halves.size() == 6u);
    BOOST_TEST(halves.size_bytes() == 12u);

    BOOST_TEST(view.at(2) == 7u);
    view.at(1) = 8;
    BOOST_TEST(owner[1] == 8u);
    BOOST_CHECK_THROW(view.at(3), std::out_of_range);
    BOOST_CHECK_THROW(bq::flexarray_view<int>().at(0), std::out_of_range);
    static_assert(std::same_as<decltype(view.at(0)), std::uint32_t&>);
    static_assert(std::same_as<decltype(bq::flexarray_view<int const>().at(0)), int const&>);
}

BOOST_AUTO_TEST_CASE(deduces_view_and_ref_types) {
    using owner = bq::pmr::flexarray<int, position>;
    using allocator = owner::allocator_type;
    owner array(2, 0);
    owner const& constant = array;

    bq::flexarray_view view(array);
    static_assert(std::same_as<decltype(view), bq::flexarray_view<int, position>>);
    bq::flexarray_view const_view(constant);
    static_assert(std::same_as<decltype(const_view), bq::flexarray_view<int const, position>>);
    bq::flexarray_view view_copy(view.first(1));
    static_assert(std::same_as<decltype(view_copy), bq::flexarray_view<int, position>>);

    bq::flexarray_ref ref(array);
    static_assert(std::same_as<decltype(ref), bq::flexarray_ref<int, position, allocator>>);
    bq::flexarray_ref const_ref(constant);
    static_assert(
        std::same_as<decltype(const_ref), bq::flexarray_ref<int const, position, allocator>>);
    bq::flexarray_ref ref_copy(ref);
    static_assert(std::same_as<decltype(ref_copy), decltype(ref)>);

    bq::flexarray_view from_ref(ref);
    static_assert(std::same_as<decltype(from_ref), bq::flexarray_view<int, position>>);
    bq::flexarray_view from_const_ref(const_ref);
    static_assert(std::same_as<decltype(from_const_ref), bq::flexarray_view<int const, position>>);
    bq::flexarray_view from_const_handle(std::as_const(ref));
    static_assert(std::same_as<decltype(from_const_handle), bq::flexarray_view<int, position>>);
    BOOST_TEST(from_const_handle.data() == array.data());

    std::vector<float> values(3);
    bq::flexarray_view untagged(values);
    static_assert(std::same_as<decltype(untagged), bq::flexarray_view<float>>);
    bq::flexarray_view const_untagged(std::as_const(values));
    static_assert(std::same_as<decltype(const_untagged), bq::flexarray_view<float const>>);
    bq::flexarray_view from_span{std::span<float>(values)};
    static_assert(std::same_as<decltype(from_span), bq::flexarray_view<float>>);
    BOOST_TEST(untagged.size() == 3u);

    static_assert(!view_deducible<owner>);
    static_assert(!view_deducible<owner const>);
    static_assert(!ref_deducible<owner>);
    static_assert(!ref_deducible<owner const>);
    static_assert(!view_deducible<std::vector<float>>);
    static_assert(!view_deducible<std::vector<std::string>&>);
    static_assert(!view_deducible<std::list<int>&>);
}

BOOST_AUTO_TEST_CASE(range_adaptors_strip_tags_by_design) {
    using positions = bq::flexarray<int, position>;
    using normals = bq::flexarray<int, normal>;
    normals source(2, 3);

    bq::flexarray<int> untagged(std::from_range, source | std::views::all);
    BOOST_TEST((elements(untagged) == std::vector<int>{3, 3}));
    positions retagged(std::from_range, source | std::views::take(1));
    BOOST_TEST((elements(retagged) == std::vector<int>{3}));
    retagged.assign_range(std::views::all(source));
    BOOST_TEST((elements(retagged) == std::vector<int>{3, 3}));
    bq::flexarray_view<int, position> view(source | std::views::all);
    BOOST_TEST(view.data() == source.data());

    static_assert(
        std::constructible_from<positions, std::from_range_t, std::ranges::ref_view<normals>>);
    static_assert(range_assignable<positions, std::ranges::ref_view<normals>>);
}

BOOST_AUTO_TEST_CASE(fancy_pointer_handles_are_preserved_until_release) {
    ticket_arena arena;
    {
        using array = bq::flexarray<int, void, ticket_allocator<int>>;
        static_assert(std::same_as<decltype(std::declval<array&>().data()), int*>);
        array original(ticket_heap_ints, 1, ticket_allocator<int>(arena));
        array moved(std::move(original));
        moved.resize(ticket_heap_ints + 2, 2);
        auto grown = std::vector<int>(ticket_heap_ints, 1);
        grown.insert(grown.end(), {2, 2});
        BOOST_TEST((elements(moved) == grown));
        array copy(moved);
        array assigned(ticket_allocator<int>{arena});
        assigned = std::move(copy);
        assigned.assign(ticket_heap_ints + 1, 7);
        swap(assigned, moved);
        BOOST_TEST((elements(moved) == std::vector<int>(ticket_heap_ints + 1, 7)));
        BOOST_TEST(arena.outstanding.size() == 2u);
    }
    BOOST_TEST(arena.allocations == 4u);
    BOOST_TEST(arena.outstanding.empty());
    BOOST_TEST(arena.mismatched_releases == 0u);
}

BOOST_AUTO_TEST_CASE(non_trivial_pointer_handles_live_only_while_owning_heap_storage) {
    using byte_handle = tracked_pointer<std::byte>;
    static_assert(!std::is_trivially_copyable_v<byte_handle>);
    constexpr auto heap_count = ticket_heap_ints;
    ticket_arena arena;
    {
        using array = bq::flexarray<int, void, tracked_allocator<int>>;
        using words = bq::flexarray<std::uint32_t, void, tracked_allocator<std::uint32_t>>;
        tracked_allocator<int> allocator(arena);
        array first(heap_count, 1, allocator);
        array second(1, 2, allocator);
        BOOST_TEST(byte_handle::live == 1);

        array moved(std::move(first));
        BOOST_TEST(byte_handle::live == 1);
        swap(moved, second);
        swap(moved, second);
        BOOST_TEST(byte_handle::live == 1);
        array other(heap_count + 1, 3, allocator);
        swap(moved, other);
        BOOST_TEST(byte_handle::live == 2);
        BOOST_TEST((elements(moved) == std::vector<int>(heap_count + 1, 3)));
        BOOST_TEST((elements(other) == std::vector<int>(heap_count, 1)));

        second = std::move(other);
        BOOST_TEST(byte_handle::live == 2);
        moved.resize(1);
        BOOST_TEST(byte_handle::live == 1);
        moved.resize(heap_count + 2, 4);
        BOOST_TEST(byte_handle::live == 2);

        array extracted = bq::flexarray_ref<int, void, tracked_allocator<int>>(moved).extract();
        auto retyped = bq::flexarray_cast<words>(std::move(extracted));
        BOOST_TEST(retyped.size() == heap_count + 2);
        BOOST_TEST(byte_handle::live == 2);
        second.clear();
        BOOST_TEST(byte_handle::live == 1);
        BOOST_TEST(arena.outstanding.size() == 1u);
    }
    BOOST_TEST(byte_handle::live == 0);
    BOOST_TEST(arena.allocations == 3u);
    BOOST_TEST(arena.outstanding.empty());
    BOOST_TEST(arena.mismatched_releases == 0u);
}

BOOST_AUTO_TEST_CASE(raw_pointer_owners_have_no_representation_overhead) {
    static_assert(sizeof(bq::flexarray<int>) == sizeof(int*) + sizeof(std::size_t));
    static_assert(sizeof(bq::pmr::flexarray<int>) ==
                  sizeof(int*) + sizeof(std::size_t) + sizeof(std::pmr::memory_resource*));
}

BOOST_AUTO_TEST_CASE(supports_uses_allocator_construction_and_pmr_containers) {
    counting_resource resource;
    counting_resource other_resource;
    static_assert(
        std::uses_allocator_v<bq::pmr::flexarray<int>, std::pmr::polymorphic_allocator<>>);

    auto sized = std::make_obj_using_allocator<bq::pmr::flexarray<int>>(
        std::pmr::polymorphic_allocator<>(&resource), 3, 7);
    BOOST_TEST(sized.get_allocator().resource() == &resource);
    BOOST_TEST((elements(sized) == std::vector<int>{7, 7, 7}));

    bq::pmr::flexarray<int> extended(sized, pmr_allocator<int>(&other_resource));
    BOOST_TEST(extended.get_allocator().resource() == &other_resource);
    BOOST_TEST((extended == sized));

    std::pmr::vector<bq::pmr::flexarray<int>> nested(&resource);
    nested.emplace_back(2, 5);
    nested.push_back(extended);
    BOOST_TEST(nested[0].get_allocator().resource() == &resource);
    BOOST_TEST(nested[1].get_allocator().resource() == &resource);
    BOOST_TEST((elements(nested[1]) == std::vector<int>{7, 7, 7}));
}

BOOST_AUTO_TEST_CASE(construction_from_a_const_view_copies_into_aligned_storage) {
    counting_resource resource;
    std::vector<std::uint32_t> source(heap_ints, 0);
    std::iota(source.begin(), source.end(), 1u);
    bq::flexarray_view<std::uint32_t const> const view(source.data(), source.size());

    bq::pmr::flexarray<std::uint32_t> copy(view, pmr_allocator<std::uint32_t>(&resource));
    BOOST_TEST((elements(copy) == source));
    BOOST_TEST(copy.data() != source.data());
    BOOST_TEST(aligned_to(copy.data(), block_alignment(heap_ints * sizeof(std::uint32_t))));
    BOOST_TEST(resource.allocations.size() == 1u);

    bq::flexarray<std::uint32_t> defaulted(view);
    BOOST_TEST((elements(defaulted) == source));

    bq::flexarray<std::uint32_t> empty(bq::flexarray_view<std::uint32_t const>{});
    BOOST_TEST(empty.empty());

    static_assert(std::constructible_from<bq::flexarray<std::uint32_t>,
                                          bq::flexarray_view<std::uint32_t const>>);
    static_assert(!std::convertible_to<bq::flexarray_view<std::uint32_t const>,
                                       bq::flexarray<std::uint32_t>>);
    static_assert(std::uses_allocator_v<bq::pmr::flexarray<std::uint32_t>,
                                        std::pmr::polymorphic_allocator<>>);
    auto const built = std::make_obj_using_allocator<bq::pmr::flexarray<std::uint32_t>>(
        std::pmr::polymorphic_allocator<>(&resource), view);
    BOOST_TEST(built.get_allocator().resource() == &resource);
    BOOST_TEST((elements(built) == source));
}

BOOST_AUTO_TEST_CASE(copy_construction_across_allocator_types_copies_elements) {
    counting_resource resource;
    constexpr std::size_t heap_shorts = bq::test::heap_count<std::uint16_t>;
    bq::flexarray<std::uint16_t> source(heap_shorts, std::uint16_t{9});
    source[0] = 1;

    bq::pmr::flexarray<std::uint16_t> into_pmr(source, pmr_allocator<std::uint16_t>(&resource));
    BOOST_TEST((elements(into_pmr) == elements(source)));
    BOOST_TEST(into_pmr.get_allocator().resource() == &resource);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(aligned_to(into_pmr.data(), block_alignment(heap_shorts * sizeof(std::uint16_t))));

    bq::flexarray<std::uint16_t> back(into_pmr);
    BOOST_TEST((elements(back) == elements(source)));
    BOOST_TEST(back.data() != into_pmr.data());

    static_assert(!std::convertible_to<bq::flexarray<std::uint16_t> const&,
                                       bq::pmr::flexarray<std::uint16_t>>);
    auto const built = std::make_obj_using_allocator<bq::pmr::flexarray<std::uint16_t>>(
        std::pmr::polymorphic_allocator<>(&resource), source);
    BOOST_TEST(built.get_allocator().resource() == &resource);
    BOOST_TEST((elements(built) == elements(source)));
}

BOOST_AUTO_TEST_CASE(over_aligned_elements_need_suitably_aligned_allocators) {
    static_assert(!default_owner_supports<over_aligned>);
    static_assert(owner_supports<over_aligned, bq::aligned_allocator<over_aligned, 128>>);

    counting_resource resource;
    using allocator = bq::pmr::aligned_allocator<over_aligned, 256>;
    bq::flexarray<over_aligned, void, allocator> array(2, allocator(&resource));
    BOOST_TEST(aligned_to(array.data(), 256));
    array.resize(3);
    BOOST_TEST(aligned_to(array.data(), 256));
    BOOST_TEST((resource.allocations == std::vector<resource_call>{{256, 256}, {384, 256}}));
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(flexarray_view)

BOOST_AUTO_TEST_CASE(borrows_owner_elements_with_span_like_access) {
    bq::flexarray<std::uint16_t, position> owner(std::from_range,
                                                 std::vector<std::uint16_t>{1, 2, 3});
    bq::flexarray_view<std::uint16_t, position> view = owner;
    BOOST_TEST(view.data() == owner.data());
    BOOST_TEST(view.size() == 3u);
    BOOST_TEST(view.size_bytes() == 6u);
    BOOST_TEST(!view.empty());
    BOOST_TEST(view.front() == 1);
    BOOST_TEST(view.back() == 3);
    view[1] = 7;
    BOOST_TEST(owner[1] == 7);
    BOOST_TEST((std::vector<int>(view.begin(), view.end()) == std::vector<int>{1, 7, 3}));
    BOOST_TEST((std::vector<int>(view.rbegin(), view.rend()) == std::vector<int>{3, 7, 1}));

    bq::flexarray_view<int> const empty;
    BOOST_TEST(empty.empty());
    BOOST_TEST(empty.data() == nullptr);
    BOOST_TEST(empty.size_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(const_iteration_is_read_only_without_changing_handle_constness) {
    auto check = []<class View>() {
        using view_type = std::remove_const_t<View>;
        using element_type = typename view_type::element_type;
        using const_iterator = typename view_type::const_iterator;
        using const_reverse_iterator = typename view_type::const_reverse_iterator;
        static_assert(std::contiguous_iterator<const_iterator>);
        static_assert(std::random_access_iterator<const_reverse_iterator>);
        static_assert(std::same_as<std::iter_reference_t<const_iterator>, int const&>);
        static_assert(std::same_as<std::iter_reference_t<const_reverse_iterator>, int const&>);
        static_assert(!std::indirectly_writable<const_iterator, int>);
        static_assert(!std::indirectly_writable<const_reverse_iterator, int>);
        static_assert(requires(View& view) {
            { view.cbegin() } noexcept -> std::same_as<const_iterator>;
            { view.cend() } noexcept -> std::same_as<const_iterator>;
            { view.crbegin() } noexcept -> std::same_as<const_reverse_iterator>;
            { view.crend() } noexcept -> std::same_as<const_reverse_iterator>;
        });

        int values[] = {1, 2, 3};
        View view(values, 3);
        static_assert(std::same_as<decltype(*view.begin()), element_type&>);
        static_assert(std::same_as<decltype(*view.rbegin()), element_type&>);
        static_assert(std::indirectly_writable<decltype(view.begin()), int> ==
                      !std::is_const_v<element_type>);
        static_assert(std::indirectly_writable<decltype(view.rbegin()), int> ==
                      !std::is_const_v<element_type>);
        BOOST_TEST((std::vector<int>(view.cbegin(), view.cend()) == std::vector<int>{1, 2, 3}));
        BOOST_TEST((std::vector<int>(view.crbegin(), view.crend()) == std::vector<int>{3, 2, 1}));
        BOOST_TEST(view.cend() - view.cbegin() == 3);
        BOOST_TEST((view.crend() - view.crbegin()) == 3);
        BOOST_TEST(view.crbegin().base() == view.cend());
        BOOST_TEST(view.crend().base() == view.cbegin());
        if constexpr (!std::is_const_v<element_type>) {
            *view.begin() = 4;
            *view.rbegin() = 5;
            BOOST_TEST(*view.cbegin() == 4);
            BOOST_TEST(*view.crbegin() == 5);
        }

        View empty;
        BOOST_TEST(empty.cbegin() == empty.cend());
        BOOST_TEST(empty.cbegin() == nullptr);
        BOOST_TEST((empty.crbegin() == empty.crend()));
        View empty_at_end(values + 3, 0);
        BOOST_TEST(empty_at_end.cbegin() == empty_at_end.cend());
        BOOST_TEST(empty_at_end.cbegin() == values + 3);
        BOOST_TEST((empty_at_end.crbegin() == empty_at_end.crend()));
    };
    check.template operator()<bq::flexarray_view<int, position>>();
    check.template operator()<bq::flexarray_view<int, position> const>();
    check.template operator()<bq::flexarray_view<int const, position>>();
    check.template operator()<bq::flexarray_view<int const, position> const>();
}

BOOST_AUTO_TEST_CASE(conversions_follow_tags_constness_and_owner_lifetime) {
    using owner = bq::flexarray<int, position>;
    using view = bq::flexarray_view<int, position>;
    using const_view = bq::flexarray_view<int const, position>;

    static_assert(std::is_convertible_v<owner&, view>);
    static_assert(std::is_convertible_v<owner&, const_view>);
    static_assert(std::is_convertible_v<owner const&, const_view>);
    static_assert(!std::is_constructible_v<view, owner const&>);
    static_assert(std::is_convertible_v<view, const_view>);
    static_assert(!std::is_constructible_v<view, const_view>);

    static_assert(!std::is_constructible_v<view, owner>);
    static_assert(!std::is_constructible_v<view, owner&&>);
    static_assert(!std::is_constructible_v<const_view, owner>);
    static_assert(!std::is_constructible_v<const_view, owner const&&>);
    static_assert(!std::is_convertible_v<owner, const_view>);

    static_assert(!std::is_constructible_v<bq::flexarray_view<int, normal>, owner&>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<int>, owner&>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<int, normal>, view>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<int const>, view>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<long, position>, owner&>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<unsigned, position>, view>);

    owner array(2, 3);
    view mutable_view = array;
    const_view read_only = mutable_view;
    BOOST_TEST(read_only.data() == array.data());
    BOOST_TEST(read_only.size() == 2u);
}

BOOST_AUTO_TEST_CASE(slicing_retains_tag_and_follows_span_constness) {
    bq::flexarray<int, position> owner(std::from_range, std::vector<int>{1, 2, 3, 4, 5});
    bq::flexarray_view<int, position> const view = owner;

    auto first = view.first(2);
    auto last = view.last(2);
    auto middle = view.subspan(1, 3);
    auto tail = view.subspan(3);
    static_assert(std::same_as<decltype(first), bq::flexarray_view<int, position>>);
    static_assert(std::same_as<decltype(last), bq::flexarray_view<int, position>>);
    static_assert(std::same_as<decltype(middle), bq::flexarray_view<int, position>>);
    BOOST_TEST((elements(first) == std::vector<int>{1, 2}));
    BOOST_TEST((elements(last) == std::vector<int>{4, 5}));
    BOOST_TEST((elements(middle) == std::vector<int>{2, 3, 4}));
    BOOST_TEST((elements(tail) == std::vector<int>{4, 5}));
    BOOST_TEST(view.subspan(5).empty());

    static_assert(std::same_as<decltype(view[0]), int&>);
    middle.front() = 9;
    BOOST_TEST(owner[1] == 9);
    static_assert(
        std::same_as<decltype(bq::flexarray_view<int const, position>(view)[0]), int const&>);
}

BOOST_AUTO_TEST_CASE(integrates_with_contiguous_ranges_and_spans) {
    using view = bq::flexarray_view<int, position>;
    using owner = bq::flexarray<int, position>;
    static_assert(std::ranges::contiguous_range<view>);
    static_assert(std::ranges::sized_range<view>);
    static_assert(std::ranges::borrowed_range<view>);
    static_assert(std::ranges::view<view>);
    static_assert(std::ranges::contiguous_range<owner>);
    static_assert(std::ranges::sized_range<owner const>);
    static_assert(!std::ranges::borrowed_range<owner>);

    owner array(std::from_range, std::vector<int>{3, 1, 2});
    std::span<int> span = array;
    std::span<int const> const_span = view(array);
    BOOST_TEST(span.data() == array.data());
    BOOST_TEST(const_span.size() == 3u);
    std::ranges::sort(view(array));
    BOOST_TEST((elements(array) == std::vector<int>{1, 2, 3}));
    BOOST_TEST(std::ranges::find(view(array).subspan(1), 3) == array.data() + 2);
}

BOOST_AUTO_TEST_CASE(range_construction_propagates_size_exceptions) {
    std::array<int, 2> values{1, 2};
    throwing_size_range range{values.data(), values.data() + values.size()};
    static_assert(std::ranges::contiguous_range<throwing_size_range&>);
    static_assert(std::ranges::sized_range<throwing_size_range&>);
    static_assert(!std::is_nothrow_constructible_v<bq::flexarray_view<int>, throwing_size_range&>);
    BOOST_CHECK_THROW(bq::flexarray_view<int>{range}, std::runtime_error);

    static_assert(std::is_nothrow_constructible_v<bq::flexarray_view<int>, std::vector<int>&>);
    static_assert(std::is_nothrow_constructible_v<bq::flexarray_view<int>, std::span<int>>);
}

BOOST_AUTO_TEST_CASE(explicit_range_construction_attaches_tags_only_to_untagged_storage) {
    using view = bq::flexarray_view<int, position>;
    std::vector<int> vector{1, 2};
    view from_vector(vector);
    BOOST_TEST(from_vector.data() == vector.data());
    view from_span{std::span<int>(vector)};
    BOOST_TEST(from_span.size() == 2u);
    bq::flexarray<int> untagged(2, 0);
    view from_untagged(untagged);
    BOOST_TEST(from_untagged.data() == untagged.data());
    bq::flexarray_view<int const, position> const_from_vector(std::as_const(vector));
    BOOST_TEST(const_from_vector.data() == vector.data());

    static_assert(!std::is_convertible_v<std::vector<int>&, view>);
    static_assert(!std::is_convertible_v<std::span<int>, view>);
    static_assert(!std::is_convertible_v<bq::flexarray<int>&, view>);
    static_assert(!std::is_constructible_v<view, std::vector<int>>);
    static_assert(!std::is_constructible_v<view, bq::flexarray<int>>);
    static_assert(!std::is_constructible_v<view, bq::flexarray<int, normal>&>);
    static_assert(!std::is_constructible_v<view, bq::flexarray_view<int, normal>>);
    static_assert(
        !std::is_constructible_v<bq::flexarray_view<int>, bq::flexarray_view<int, normal>>);
    static_assert(!std::is_constructible_v<view, std::vector<int> const&>);
    static_assert(!std::is_constructible_v<view, std::vector<long>&>);
    static_assert(!std::is_constructible_v<view, std::list<int>&>);
    static_assert(std::is_constructible_v<view, std::span<int>>);
}

BOOST_AUTO_TEST_CASE(same_tag_equality_spans_owners_and_views) {
    counting_resource resource;
    bq::pmr::flexarray<long, position> owner(std::from_range, std::vector<long>{1, 2, 3},
                                             pmr_allocator<long>(&resource));
    std::vector<int> ints{2, 3};
    bq::flexarray_view<int const, position> view(ints);
    bq::flexarray_view<long, position> owner_view = owner;

    BOOST_TEST((owner_view.subspan(1) == view));
    BOOST_TEST((view == owner_view.last(2)));
    BOOST_TEST((owner == owner_view));
    BOOST_TEST((owner != view));
    BOOST_TEST((bq::flexarray<int, position>(std::from_range, ints) == view));

    using positions = bq::flexarray_view<int, position>;
    static_assert(!equality_comparable<positions, bq::flexarray_view<int, normal>>);
    static_assert(!equality_comparable<positions, bq::flexarray<int, normal>>);
    static_assert(!equality_comparable<positions, bq::flexarray_view<int>>);
    static_assert(!equality_comparable<positions, std::span<int>>);
    static_assert(!equality_comparable<positions, bq::flexarray_view<no_default const, position>>);
    BOOST_TEST(std::ranges::equal(positions(ints), bq::flexarray_view<int const, normal>(ints)));
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(flexarray_ref)

BOOST_AUTO_TEST_CASE(observes_the_referenced_owner) {
    counting_resource resource;
    bq::pmr::flexarray<int, position> owner(std::from_range, std::vector<int>{1, 2, 3},
                                            pmr_allocator<int>(&resource));
    bq::pmr::flexarray_ref<int, position> ref(owner);
    static_assert(std::same_as<decltype(ref)::value_type, int>);
    static_assert(std::same_as<decltype(ref)::tag_type, position>);
    static_assert(std::same_as<decltype(ref)::allocator_type, pmr_allocator<int>>);
    BOOST_TEST(ref.data() == owner.data());
    BOOST_TEST(ref.size() == 3u);
    BOOST_TEST(!ref.empty());
    BOOST_TEST(ref.max_size() == owner.max_size());
    BOOST_TEST(ref.get_allocator().resource() == &resource);
    BOOST_TEST(ref.front() == 1);
    BOOST_TEST(ref.back() == 3);
    BOOST_TEST(ref.at(1) == 2);
    BOOST_CHECK_THROW(ref.at(3), std::out_of_range);
    ref[1] = 7;
    BOOST_TEST(owner[1] == 7);
    BOOST_TEST((elements(ref) == std::vector<int>{1, 7, 3}));
    BOOST_TEST((std::vector<int>(ref.rbegin(), ref.rend()) == std::vector<int>{3, 7, 1}));
    static_assert(3 * sizeof(int) <= inline_capacity_bytes);
    BOOST_TEST(resource.allocations.empty());
}

template <class Owner, class Ref>
std::pair<std::size_t, std::size_t> sizes_around_resize(Owner& owner, Ref ref, std::size_t count) {
    auto const before = owner.size();
    ref.resize(count);
    return {before, owner.size()};
}

BOOST_AUTO_TEST_CASE(structural_mutation_updates_the_actual_owner) {
    counting_resource resource;
    bq::pmr::flexarray<int, position> owner(std::from_range, std::vector<int>{1, 2, 3},
                                            pmr_allocator<int>(&resource));
    bq::pmr::flexarray_ref<int, position> ref(owner);

    BOOST_TEST((sizes_around_resize(owner, ref, 5) == std::pair<std::size_t, std::size_t>(3, 5)));
    BOOST_TEST(ref.size() == 5u);
    BOOST_TEST(ref.data() == owner.data());
    BOOST_TEST((std::vector<int>(owner.begin(), owner.begin() + 3) == std::vector<int>{1, 2, 3}));

    ref.resize(6, 9);
    BOOST_TEST(owner.size() == 6u);
    BOOST_TEST(owner[5] == 9);
    ref.resize(2);
    BOOST_TEST((elements(owner) == std::vector<int>{1, 2}));

    ref.clear();
    BOOST_TEST(owner.empty());
    BOOST_TEST(owner.data() == nullptr);
    BOOST_TEST(ref.empty());
    static_assert(3 * sizeof(int) <= inline_capacity_bytes && heap_ints <= 5);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{block_call(5 * sizeof(int)),
                                                                   block_call(6 * sizeof(int))}));
    BOOST_TEST(resource.live() == 0u);
}

BOOST_AUTO_TEST_CASE(assignment_through_a_ref_copies_elements_into_the_owner) {
    counting_resource resource;
    bq::pmr::flexarray<int, position> owner(std::from_range, std::vector<int>{1, 2, 3},
                                            pmr_allocator<int>(&resource));
    bq::pmr::flexarray_ref<int, position> ref(owner);
    auto const* const original = owner.data();

    ref.assign(3, 4);
    BOOST_TEST(owner.data() == original);
    BOOST_TEST((elements(owner) == std::vector<int>{4, 4, 4}));
    ref.fill(5);
    BOOST_TEST((elements(owner) == std::vector<int>{5, 5, 5}));

    std::vector<int> untagged{6, 7};
    ref.assign_range(untagged);
    BOOST_TEST((elements(owner) == std::vector<int>{6, 7}));
    bq::flexarray<long, position> positions(2, 8);
    ref.assign_range(bq::flexarray_view<long, position>(positions));
    BOOST_TEST((elements(owner) == std::vector<int>{8, 8}));

    BOOST_CHECK_THROW(ref.assign(owner.max_size() + 1, 0), std::length_error);
    BOOST_CHECK_THROW(ref.resize(std::numeric_limits<std::size_t>::max()), std::length_error);
    BOOST_TEST((elements(owner) == std::vector<int>{8, 8}));
    static_assert(3 * sizeof(int) <= inline_capacity_bytes);
    BOOST_TEST(resource.allocations.empty());

    using ref_type = bq::pmr::flexarray_ref<int, position>;
    static_assert(range_assignable<ref_type, std::vector<int>&>);
    static_assert(!range_assignable<ref_type, bq::flexarray<int, normal>&>);
}

BOOST_AUTO_TEST_CASE(handle_copy_and_assignment_rebind_without_copying_elements) {
    counting_resource resource;
    bq::pmr::flexarray<int> first(2, 1, pmr_allocator<int>(&resource));
    bq::pmr::flexarray<int> second(3, 2, pmr_allocator<int>(&resource));
    bq::pmr::flexarray_ref<int> ref(first);
    bq::pmr::flexarray_ref<int> other(second);

    ref = other;
    BOOST_TEST(ref.data() == second.data());
    BOOST_TEST((elements(first) == std::vector<int>{1, 1}));
    ref.resize(1);
    BOOST_TEST(second.size() == 1u);
    BOOST_TEST(first.size() == 2u);

    bq::pmr::flexarray_ref<int> copy(other);
    bq::pmr::flexarray_ref<int> moved(std::move(copy));
    BOOST_TEST(moved.data() == second.data());
    ref = bq::pmr::flexarray_ref<int>(first);
    BOOST_TEST(ref.data() == first.data());
    BOOST_TEST(second.size() == 1u);
    static_assert(3 * sizeof(int) <= inline_capacity_bytes);
    BOOST_TEST(resource.allocations.empty());
    static_assert(std::is_trivially_copyable_v<bq::pmr::flexarray_ref<int>>);
    static_assert(sizeof(bq::pmr::flexarray_ref<int>) == sizeof(void*));
}

BOOST_AUTO_TEST_CASE(assigning_an_owner_to_a_ref_is_ill_formed) {
    using owner = bq::flexarray<int>;
    using ref = bq::flexarray_ref<int>;
    using const_ref = bq::flexarray_ref<int const>;

    static_assert(!std::is_assignable_v<ref&, owner&>);
    static_assert(!std::is_assignable_v<ref&, owner const&>);
    static_assert(!std::is_assignable_v<ref&, owner&&>);
    static_assert(!std::is_assignable_v<ref&, owner const&&>);
    static_assert(!std::is_assignable_v<const_ref&, owner&>);
    static_assert(!std::is_assignable_v<const_ref&, owner const&>);
    static_assert(!std::is_assignable_v<const_ref&, owner&&>);
    static_assert(!std::is_assignable_v<const_ref&, owner const&&>);

    static_assert(std::is_assignable_v<ref&, ref const&>);
    static_assert(std::is_assignable_v<const_ref&, ref>);
    static_assert(std::is_convertible_v<owner&, ref>);
    static_assert(std::is_convertible_v<owner const&, const_ref>);
    static_assert(std::is_trivially_copy_assignable_v<ref>);

    owner first(2, 1);
    owner second(2, 2);
    ref handle = first;
    handle = ref(second);
    handle[0] = 9;
    BOOST_TEST((elements(first) == std::vector<int>{1, 1}));
    BOOST_TEST((elements(second) == std::vector<int>{9, 2}));
    handle.assign_range(first);
    BOOST_TEST((elements(second) == std::vector<int>{1, 1}));
}

BOOST_AUTO_TEST_CASE(explicit_move_extracts_a_genuine_owner) {
    counting_resource resource;
    {
        bq::pmr::flexarray<int, position> owner(std::from_range, counting_from(1, heap_ints + 1),
                                                pmr_allocator<int>(&resource));
        auto const* const address = owner.data();
        bq::pmr::flexarray_ref<int, position> ref(owner);

        auto extracted = ref.extract();
        static_assert(std::same_as<decltype(extracted), bq::pmr::flexarray<int, position>>);
        BOOST_TEST(owner.empty());
        BOOST_TEST(ref.empty());
        BOOST_TEST(owner.get_allocator().resource() == &resource);
        BOOST_TEST(extracted.get_allocator().resource() == &resource);
        BOOST_TEST(extracted.data() == address);
        BOOST_TEST((elements(extracted) == counting_from(1, heap_ints + 1)));
        BOOST_TEST(resource.allocations.size() == 1u);

        ref.resize(heap_ints, 4);
        BOOST_TEST((elements(owner) == std::vector<int>(heap_ints, 4)));
    }
    BOOST_TEST((resource.deallocations ==
                std::vector<resource_call>{block_call(heap_int_bytes + sizeof(int)),
                                           block_call(heap_int_bytes)}));

    static_assert(extractable<bq::pmr::flexarray_ref<int>&>);
    static_assert(extractable<bq::pmr::flexarray_ref<int> const&>);
}

BOOST_AUTO_TEST_CASE(explicit_move_preserves_fancy_pointer_handles) {
    ticket_arena arena;
    {
        using array = bq::flexarray<int, void, ticket_allocator<int>>;
        array owner(ticket_heap_ints, 1, ticket_allocator<int>(arena));
        bq::flexarray_ref<int, void, ticket_allocator<int>> ref(owner);
        ref.resize(ticket_heap_ints + 1, 2);
        array extracted = ref.extract();
        BOOST_TEST(owner.empty());
        auto expected = std::vector<int>(ticket_heap_ints, 1);
        expected.push_back(2);
        BOOST_TEST((elements(extracted) == expected));
        BOOST_TEST(extracted.get_allocator().arena() == &arena);
        BOOST_TEST(arena.outstanding.size() == 1u);
    }
    BOOST_TEST(arena.allocations == 2u);
    BOOST_TEST(arena.outstanding.empty());
    BOOST_TEST(arena.mismatched_releases == 0u);
}

BOOST_AUTO_TEST_CASE(const_refs_are_read_only_and_borrow_only_lvalue_owners) {
    using owner = bq::flexarray<int, position>;
    using ref = bq::flexarray_ref<int, position>;
    using const_ref = bq::flexarray_ref<int const, position>;

    owner array(2, 3);
    owner const& constant = array;
    const_ref from_const(constant);
    const_ref from_mutable(array);
    ref mutable_ref(array);
    const_ref converted = mutable_ref;
    static_assert(std::same_as<const_ref::value_type, int>);
    static_assert(std::same_as<const_ref::element_type, int const>);
    static_assert(std::same_as<const_ref::allocator_type, bq::aligned_allocator<int>>);
    static_assert(std::same_as<decltype(from_const.data()), int const*>);
    static_assert(std::same_as<decltype(*from_const.begin()), int const&>);
    BOOST_TEST(from_const.data() == array.data());
    BOOST_TEST(converted.data() == array.data());
    array.resize(3, 4);
    BOOST_TEST(from_const.size() == 3u);
    BOOST_TEST(from_mutable.back() == 4);

    static_assert(std::same_as<decltype(mutable_ref[0]), int&>);

    static_assert(structurally_mutable<ref&>);
    static_assert(!structurally_mutable<const_ref&>);
    static_assert(!structurally_mutable<const_ref const&>);
    static_assert(!extractable<const_ref&>);

    static_assert(std::is_convertible_v<owner&, ref>);
    static_assert(std::is_convertible_v<owner const&, const_ref>);
    static_assert(std::is_convertible_v<ref, const_ref>);
    static_assert(!std::is_constructible_v<ref, owner const&>);
    static_assert(!std::is_constructible_v<ref, const_ref>);
    static_assert(!std::is_constructible_v<ref, owner>);
    static_assert(!std::is_constructible_v<ref, owner&&>);
    static_assert(!std::is_constructible_v<const_ref, owner>);
    static_assert(!std::is_constructible_v<const_ref, owner const&&>);
    static_assert(!std::is_constructible_v<ref, bq::flexarray<int, normal>&>);
    static_assert(!std::is_constructible_v<ref, bq::flexarray<int>&>);
    static_assert(!std::is_constructible_v<bq::flexarray_ref<int>, owner&>);
    static_assert(!std::is_constructible_v<bq::flexarray_ref<long, position>, owner&>);
    static_assert(!std::is_constructible_v<bq::flexarray_ref<unsigned, position>, ref>);
    static_assert(!std::is_constructible_v<bq::flexarray_ref<int, normal>, ref>);
    static_assert(!std::is_constructible_v<bq::pmr::flexarray_ref<int, position>, owner&>);
    static_assert(!std::is_constructible_v<ref, bq::pmr::flexarray<int, position>&>);
    static_assert(!std::is_constructible_v<ref, bq::flexarray_view<int, position>>);
    static_assert(!std::is_constructible_v<ref, std::vector<int>&>);
}

BOOST_AUTO_TEST_CASE(handle_constness_is_shallow) {
    using ref = bq::flexarray_ref<int, position>;

    bq::flexarray<int, position> owner(2, 3);
    bq::flexarray<int, position> other(1, 5);
    ref const handle(owner);
    handle[0] = 7;
    handle.resize(3, 4);
    BOOST_TEST((elements(owner) == std::vector<int>{7, 3, 4}));
    bq::flexarray<int, position> extracted = handle.extract();
    BOOST_TEST(owner.empty());
    BOOST_TEST((elements(extracted) == std::vector<int>{7, 3, 4}));

    static_assert(std::same_as<decltype(handle.data()), int*>);
    static_assert(std::same_as<decltype(handle[0]), int&>);
    static_assert(std::same_as<decltype(*handle.begin()), int&>);
    static_assert(std::same_as<decltype(*handle.rbegin()), int&>);
    static_assert(std::same_as<decltype(handle.cbegin()), int const*>);
    static_assert(std::same_as<decltype(*handle.crbegin()), int const&>);
    static_assert(structurally_mutable<ref const&>);
    static_assert(extractable<ref const&>);
    static_assert(!std::is_assignable_v<ref const&, ref>);
    static_assert(std::is_assignable_v<ref&, ref>);
    static_assert(std::is_trivially_copyable_v<ref>);

    ref rebound(owner);
    rebound = ref(other);
    BOOST_TEST(rebound.data() == other.data());
}

BOOST_AUTO_TEST_CASE(same_type_refs_stay_bound_through_structural_changes) {
    using owner_type = bq::flexarray<std::uint32_t, position>;
    using ref = bq::flexarray_ref<std::uint32_t, position>;
    using const_ref = bq::flexarray_ref<std::uint32_t const, position>;
    using retagged = bq::flexarray_ref<std::uint32_t, normal>;

    owner_type owner(2, 1);
    ref first(owner);
    ref second(owner);
    const_ref reader(owner);
    auto renamed = bq::flexarray_cast<retagged>(owner);

    owner.resize(3, 2);
    first.assign(4, 3);
    BOOST_TEST((elements(second) == std::vector<std::uint32_t>{3, 3, 3, 3}));
    second.resize(1);
    BOOST_TEST(first.size() == 1u);
    BOOST_TEST(reader.data() == owner.data());
    BOOST_TEST(renamed.data() == owner.data());

    owner_type taken = std::move(owner);
    BOOST_TEST(first.empty());
    BOOST_TEST(reader.empty());
    owner = owner_type(2, 5);
    BOOST_TEST((elements(reader) == std::vector<std::uint32_t>{5, 5}));
    swap(owner, taken);
    BOOST_TEST((elements(first) == std::vector<std::uint32_t>{3}));

    owner_type extracted = second.extract();
    BOOST_TEST(first.empty());
    BOOST_TEST(renamed.empty());
    renamed.resize(2, 6);
    BOOST_TEST((elements(owner) == std::vector<std::uint32_t>{6, 6}));
    BOOST_TEST((elements(extracted) == std::vector<std::uint32_t>{3}));
}

BOOST_AUTO_TEST_CASE(converts_to_same_tag_views_and_ranges) {
    using ref = bq::flexarray_ref<int, position>;
    using const_ref = bq::flexarray_ref<int const, position>;
    using view = bq::flexarray_view<int, position>;
    using const_view = bq::flexarray_view<int const, position>;

    bq::flexarray<int, position> owner(3, 1);
    ref handle(owner);
    view borrowed = handle;
    const_view read_only = const_ref(owner);
    view from_temporary = ref(owner);
    BOOST_TEST(borrowed.data() == owner.data());
    BOOST_TEST(read_only.size() == 3u);
    BOOST_TEST(from_temporary.data() == owner.data());
    std::span<int> span = handle;
    BOOST_TEST(span.data() == owner.data());

    static_assert(std::is_convertible_v<ref&, view>);
    static_assert(std::is_convertible_v<ref, view>);
    static_assert(std::is_convertible_v<ref&, const_view>);
    static_assert(std::is_convertible_v<ref const&, view>);
    static_assert(std::is_convertible_v<ref const&, const_view>);
    static_assert(std::is_convertible_v<const_ref, const_view>);
    static_assert(!std::is_constructible_v<view, const_ref>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<int, normal>, ref&>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<int>, ref&>);
    static_assert(!std::is_constructible_v<bq::flexarray_view<unsigned, position>, ref&>);

    static_assert(std::ranges::contiguous_range<ref>);
    static_assert(std::ranges::sized_range<ref const>);
    static_assert(std::ranges::borrowed_range<ref>);
    static_assert(std::same_as<std::ranges::range_reference_t<ref const>, int&>);
}

BOOST_AUTO_TEST_CASE(same_tag_equality_spans_refs_owners_and_views) {
    counting_resource resource;
    bq::pmr::flexarray<long, position> longs(std::from_range, std::vector<long>{1, 2},
                                             pmr_allocator<long>(&resource));
    bq::flexarray<int, position> ints(std::from_range, std::vector<int>{1, 2});
    bq::pmr::flexarray_ref<long, position> long_ref(longs);
    bq::flexarray_ref<int const, position> int_ref(ints);

    BOOST_TEST((long_ref == int_ref));
    BOOST_TEST((long_ref == ints));
    BOOST_TEST((ints == long_ref));
    BOOST_TEST((int_ref == bq::flexarray_view<long, position>(longs)));
    ints[1] = 3;
    BOOST_TEST((long_ref != int_ref));

    using positions = bq::flexarray_ref<int, position>;
    static_assert(equality_comparable<positions, bq::flexarray_ref<long const, position>>);
    static_assert(!equality_comparable<positions, bq::flexarray_ref<int, normal>>);
    static_assert(!equality_comparable<positions, bq::flexarray<int, normal>>);
    static_assert(!equality_comparable<positions, bq::flexarray_view<int>>);
    static_assert(!equality_comparable<positions, std::vector<int>>);
    static_assert(!equality_comparable<positions, bq::flexarray<no_default, position>>);
}

BOOST_AUTO_TEST_CASE(cross_type_equality_does_not_require_a_common_reference) {
    struct right_value {
        int value;
    };
    struct left_value {
        int value;
        bool operator==(right_value const& other) const { return value == other.value; }
    };
    static_assert(!std::equality_comparable_with<left_value const&, right_value const&>);

    bq::flexarray<left_value, position> left(2, left_value{1});
    bq::flexarray<right_value, position> right(2, right_value{1});
    bq::flexarray_ref<left_value, position> ref(left);
    bq::flexarray_view<right_value const, position> view(right);

    BOOST_TEST((left == right));
    BOOST_TEST((right == left));
    BOOST_TEST((ref == view));
    BOOST_TEST((view == ref));
    right[1].value = 2;
    BOOST_TEST((left != right));
    BOOST_TEST((ref != view));
    right.resize(1);
    BOOST_TEST((left != right));
}

BOOST_AUTO_TEST_CASE(structural_mutation_through_a_ref_keeps_that_ref_usable) {
    bq::flexarray<int, position> owner(3, 1);
    bq::flexarray_ref<int, position> ref(owner);
    bq::flexarray_view<int, position> stale = owner;

    ref.resize(5, 2);
    BOOST_TEST(ref.size() == 5u);
    BOOST_TEST(ref.data() == owner.data());
    BOOST_TEST(stale.size() == 3u);
    ref[4] = 6;
    BOOST_TEST(owner[4] == 6);

    ref.clear();
    ref.assign(2, 7);
    BOOST_TEST((elements(ref) == std::vector<int>{7, 7}));
    BOOST_TEST((elements(owner) == std::vector<int>{7, 7}));
}

BOOST_AUTO_TEST_CASE(failed_allocation_through_a_ref_leaves_the_owner_unchanged) {
    alignas(64) std::byte buffer[128];
    std::pmr::monotonic_buffer_resource limited(buffer, sizeof(buffer),
                                                std::pmr::null_memory_resource());
    bq::pmr::flexarray<int> owner(3, 4, pmr_allocator<int>(&limited));
    int const* address = owner.data();
    bq::pmr::flexarray_ref<int> ref(owner);

    BOOST_CHECK_THROW(ref.resize(100), std::bad_alloc);
    BOOST_CHECK_THROW(ref.assign(100, 1), std::bad_alloc);
    BOOST_CHECK_THROW(ref.assign_range(std::vector<int>(100, 1)), std::bad_alloc);
    BOOST_TEST(owner.data() == address);
    BOOST_TEST((elements(owner) == std::vector<int>{4, 4, 4}));
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(flexarray_cast)

BOOST_AUTO_TEST_CASE(cast_error_retains_its_reason_and_names_it) {
    static_assert(std::derived_from<bq::flexarray_cast_error, std::runtime_error>);
    bq::flexarray_cast_error size(bq::flexarray_cast_errc::incompatible_size);
    bq::flexarray_cast_error alignment(bq::flexarray_cast_errc::insufficient_alignment);
    BOOST_TEST((size.reason() == bq::flexarray_cast_errc::incompatible_size));
    BOOST_TEST((alignment.reason() == bq::flexarray_cast_errc::insufficient_alignment));
    BOOST_TEST(std::string(size.what()) == "bq::flexarray_cast_error: incompatible_size");
    BOOST_TEST(std::string(alignment.what()) == "bq::flexarray_cast_error: insufficient_alignment");

    for (auto reason :
         {static_cast<bq::flexarray_cast_errc>(7), static_cast<bq::flexarray_cast_errc>(-1)}) {
        bq::flexarray_cast_error error(reason);
        BOOST_TEST((error.reason() == reason));
        BOOST_TEST(std::string(error.what()) == "bq::flexarray_cast_error: unknown");
    }
}

BOOST_AUTO_TEST_CASE(retags_views_explicitly) {
    std::vector<int> ints{1, 2, 3};
    bq::flexarray_view<int, position> positions(ints);

    auto normals = bq::flexarray_cast<bq::flexarray_view<int, normal>>(positions);
    static_assert(std::same_as<decltype(normals), bq::flexarray_view<int, normal>>);
    BOOST_TEST(normals.data() == ints.data());
    BOOST_TEST(normals.size() == 3u);

    auto untagged = bq::flexarray_cast<bq::flexarray_view<int const>>(normals);
    BOOST_TEST(untagged.data() == ints.data());
    BOOST_TEST(untagged.size() == 3u);
}

BOOST_AUTO_TEST_CASE(retypes_borrowed_elements_with_size_and_alignment_checks) {
    bq::flexarray<std::byte> bytes(8);
    bq::flexarray_view<std::byte> view = bytes;

    auto words = bq::flexarray_cast<bq::flexarray_view<std::uint32_t, position>>(view);
    BOOST_TEST(static_cast<void*>(words.data()) == static_cast<void*>(bytes.data()));
    BOOST_TEST(words.size() == 2u);
    words[1] = 0x01020304;
    BOOST_TEST(words[1] == 0x01020304u);

    auto halves = bq::flexarray_cast<bq::flexarray_view<std::uint16_t>>(view);
    BOOST_TEST(halves.size() == 4u);

    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::flexarray_view<std::uint32_t>>(view.first(6)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::incompatible_size));
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::flexarray_view<std::uint32_t>>(view.subspan(2, 4)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::insufficient_alignment));

    auto empty =
        bq::flexarray_cast<bq::flexarray_view<std::uint64_t>>(bq::flexarray_view<std::byte>());
    BOOST_TEST(empty.empty());
    BOOST_TEST(empty.data() == nullptr);
}

struct alignas(16) lane16 {
    std::byte bytes[16];
};

struct alignas(32) lane32 {
    std::byte bytes[32];
};

struct alignas(64) lane64 {
    std::byte bytes[64];
};

template <class Owner>
void check_heap_casts_to_types_that_fit(Owner& sixteen, Owner& thirty_two, Owner& forty_eight,
                                        Owner& sixty_four) {
    static_assert(16 > inline_capacity_bytes);
    using bytes_view = bq::flexarray_view<std::byte>;
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<lane16>>(bytes_view(sixteen)).size() == 1u);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<lane32>>(bytes_view(thirty_two)).size() == 1u);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<lane16>>(bytes_view(forty_eight)).size() ==
               3u);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<lane64>>(bytes_view(sixty_four)).size() == 1u);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<lane32>>(bytes_view(sixty_four)).size() == 2u);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::flexarray_view<lane32>>(bytes_view(forty_eight)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::incompatible_size));
    BOOST_CHECK_EXCEPTION(
        bq::flexarray_cast<bq::flexarray_view<lane32>>(bytes_view(sixty_four).subspan(16, 32)),
        bq::flexarray_cast_error, cast_fails_with(bq::flexarray_cast_errc::insufficient_alignment));
}

BOOST_AUTO_TEST_CASE(heap_payloads_are_aligned_for_every_type_that_fits_them) {
    bq::flexarray<std::byte> sixteen(16);
    bq::flexarray<std::byte> thirty_two(32);
    bq::flexarray<std::byte> forty_eight(48);
    bq::flexarray<std::byte> sixty_four(64);
    check_heap_casts_to_types_that_fit(sixteen, thirty_two, forty_eight, sixty_four);

    BOOST_TEST(bq::flexarray_cast<bq::flexarray_ref<lane32>>(thirty_two).size() == 1u);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_ref<lane64>>(sixty_four).size() == 1u);
    auto lanes = bq::flexarray_cast<bq::flexarray<lane32>>(std::move(sixty_four));
    BOOST_TEST(lanes.size() == 2u);
    BOOST_TEST(aligned_to(lanes.data(), 64));

    counting_resource resource;
    auto pmr_bytes = [&](std::size_t count) {
        return bq::pmr::flexarray<std::byte>(count, pmr_allocator<std::byte>(&resource));
    };
    auto pmr_sixteen = pmr_bytes(16);
    auto pmr_thirty_two = pmr_bytes(32);
    auto pmr_forty_eight = pmr_bytes(48);
    auto pmr_sixty_four = pmr_bytes(64);
    check_heap_casts_to_types_that_fit(pmr_sixteen, pmr_thirty_two, pmr_forty_eight,
                                       pmr_sixty_four);
    BOOST_TEST((resource.allocations ==
                std::vector<resource_call>{{16, 16}, {32, 32}, {48, 32}, {64, 64}}));
    BOOST_TEST(bq::flexarray_cast<bq::pmr::flexarray_ref<lane32>>(pmr_thirty_two).size() == 1u);
    auto pmr_lanes = bq::flexarray_cast<bq::pmr::flexarray<lane64>>(std::move(pmr_sixty_four));
    BOOST_TEST(pmr_lanes.size() == 1u);
}

BOOST_AUTO_TEST_CASE(empty_casts_succeed_and_keep_aligned_addresses) {
    using words = bq::flexarray_view<std::uint32_t>;
    bq::flexarray<std::byte> bytes(16);
    bq::flexarray_view<std::byte> all = bytes;

    auto aligned = bq::flexarray_cast<words>(all.subspan(4, 0));
    BOOST_TEST(aligned.empty());
    BOOST_TEST(static_cast<void*>(aligned.data()) == static_cast<void*>(bytes.data() + 4));

    auto misaligned = bq::flexarray_cast<words>(all.subspan(3, 0));
    BOOST_TEST(misaligned.empty());
    BOOST_TEST(misaligned.data() == nullptr);

    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<words>(all.subspan(3, 4)), bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::insufficient_alignment));

    bq::flexarray<std::byte> empty_owner;
    BOOST_TEST(bq::flexarray_cast<words>(empty_owner).data() == nullptr);
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_ref<std::uint32_t>>(empty_owner).data() == nullptr);
}

BOOST_AUTO_TEST_CASE(borrows_views_from_lvalue_owners_refs_and_views_only) {
    using owner = bq::flexarray<std::uint32_t, position>;
    using ref = bq::flexarray_ref<std::uint32_t, position>;
    using const_ref = bq::flexarray_ref<std::uint32_t const, position>;
    using view = bq::flexarray_view<std::uint16_t, normal>;
    using const_view = bq::flexarray_view<std::uint16_t const, normal>;

    owner words(2, 0);
    auto from_owner = bq::flexarray_cast<view>(words);
    auto from_const_owner = bq::flexarray_cast<const_view>(std::as_const(words));
    auto from_ref = bq::flexarray_cast<view>(ref(words));
    auto from_const_ref = bq::flexarray_cast<const_view>(const_ref(words));
    for (void const* data : {static_cast<void const*>(from_owner.data()),
                             static_cast<void const*>(from_const_owner.data()),
                             static_cast<void const*>(from_ref.data()),
                             static_cast<void const*>(from_const_ref.data())}) {
        BOOST_TEST(data == static_cast<void const*>(words.data()));
    }
    BOOST_TEST(from_ref.size() == 4u);

    static_assert(castable<view, owner&>);
    static_assert(castable<const_view, owner const&>);
    static_assert(castable<view, ref>);
    static_assert(castable<view, ref&>);
    static_assert(castable<view, ref const&>);
    static_assert(castable<view, bq::flexarray_view<std::uint32_t>>);
    static_assert(!castable<view, owner>);
    static_assert(!castable<view, owner&&>);
    static_assert(!castable<const_view, owner>);
    static_assert(!castable<const_view, owner const&&>);
    static_assert(!castable<view, owner const&>);
    static_assert(!castable<view, const_ref>);
    static_assert(!castable<view, bq::flexarray_view<std::uint32_t const>>);
    static_assert(!castable<view, std::vector<std::uint32_t>&>);
    static_assert(!castable<view, std::span<std::uint32_t>>);
}

BOOST_AUTO_TEST_CASE(retyped_refs_mutate_and_extract_the_actual_owner) {
    counting_resource resource;
    {
        constexpr auto word_count = heap_bytes / sizeof(std::uint32_t);
        constexpr auto grown_bytes = (word_count + 1) * sizeof(std::uint32_t);
        bq::pmr::flexarray<std::byte> bytes(heap_bytes, pmr_allocator<std::byte>(&resource));
        auto words = bq::flexarray_cast<bq::pmr::flexarray_ref<std::uint32_t, position>>(bytes);
        static_assert(
            std::same_as<decltype(words), bq::pmr::flexarray_ref<std::uint32_t, position>>);
        BOOST_TEST(static_cast<void*>(words.data()) == static_cast<void*>(bytes.data()));
        BOOST_TEST(words.size() == word_count);

        words.assign(word_count + 1, 7);
        BOOST_TEST(bytes.size() == grown_bytes);
        BOOST_TEST(static_cast<void*>(words.data()) == static_cast<void*>(bytes.data()));
        BOOST_TEST((elements(words) == std::vector<std::uint32_t>(word_count + 1, 7)));

        auto extracted = words.extract();
        static_assert(
            std::same_as<decltype(extracted), bq::pmr::flexarray<std::uint32_t, position>>);
        BOOST_TEST(bytes.empty());
        BOOST_TEST(extracted.get_allocator().resource() == &resource);
        BOOST_TEST((elements(extracted) == std::vector<std::uint32_t>(word_count + 1, 7)));

        auto restored = bq::flexarray_cast<bq::pmr::flexarray<std::byte>>(std::move(extracted));
        BOOST_TEST(extracted.empty());
        BOOST_TEST(restored.size() == grown_bytes);
        BOOST_TEST(restored.get_allocator().resource() == &resource);
    }
    auto const calls = std::vector<resource_call>{
        block_call(heap_bytes),
        block_call((heap_bytes / sizeof(std::uint32_t) + 1) * sizeof(std::uint32_t))};
    BOOST_TEST((resource.allocations == calls));
    BOOST_TEST((resource.deallocations == calls));

    bq::pmr::flexarray<std::byte> odd(6, pmr_allocator<std::byte>(&resource));
    auto const* address = odd.data();
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::pmr::flexarray_ref<std::uint32_t>>(odd),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::incompatible_size));
    BOOST_TEST(odd.data() == address);
    BOOST_TEST(odd.size() == 6u);
}

BOOST_AUTO_TEST_CASE(refs_borrow_only_compatible_lvalue_owners_and_refs) {
    using owner = bq::flexarray<std::byte>;
    using ref = bq::flexarray_ref<std::uint32_t, position>;
    using const_ref = bq::flexarray_ref<std::uint32_t const, position>;
    using source_ref = bq::flexarray_ref<std::byte>;

    owner bytes(4);
    const_ref read_only = bq::flexarray_cast<const_ref>(std::as_const(bytes));
    ref from_ref = bq::flexarray_cast<ref>(source_ref(bytes));
    const_ref retagged = bq::flexarray_cast<const_ref>(
        bq::flexarray_cast<bq::flexarray_ref<std::uint32_t const, normal>>(from_ref));
    bytes.resize(8);
    BOOST_TEST(read_only.size() == 2u);
    BOOST_TEST(retagged.data() == from_ref.data());

    static_assert(castable<ref, owner&>);
    static_assert(castable<ref, source_ref>);
    static_assert(castable<ref, source_ref&>);
    static_assert(castable<ref, source_ref const&>);
    static_assert(castable<const_ref, owner const&>);
    static_assert(castable<const_ref, bq::flexarray_ref<std::byte const>>);
    static_assert(!castable<ref, owner>);
    static_assert(!castable<ref, owner&&>);
    static_assert(!castable<const_ref, owner>);
    static_assert(!castable<const_ref, owner const&&>);
    static_assert(!castable<ref, owner const&>);
    static_assert(!castable<ref, bq::flexarray_ref<std::byte const>>);
    static_assert(!castable<ref, bq::flexarray_view<std::byte>>);
    static_assert(!castable<ref, bq::pmr::flexarray<std::byte>&>);
    static_assert(!castable<bq::pmr::flexarray_ref<std::uint32_t>, owner&>);
    static_assert(
        !castable<bq::flexarray_ref<std::uint32_t, void, bq::aligned_allocator<std::uint32_t, 32>>,
                  owner&>);
    static_assert(!castable<ref, std::vector<std::byte>&>);
}

BOOST_AUTO_TEST_CASE(mutable_retyped_refs_keep_whole_owner_elements) {
    using words = bq::flexarray<std::uint32_t>;
    using bytes = bq::flexarray<std::byte>;
    using quads = bq::flexarray_ref<std::uint64_t>;
    using word_ref = bq::flexarray_ref<std::uint32_t>;
    using byte_ref = bq::flexarray_ref<std::byte>;
    using half_ref = bq::flexarray_ref<std::uint16_t>;

    static_assert(castable<word_ref, bytes&>);
    static_assert(castable<quads, words&>);
    static_assert(castable<quads, word_ref>);
    static_assert(castable<bq::flexarray_ref<std::uint32_t, position>, words&>);
    static_assert(!castable<byte_ref, words&>);
    static_assert(!castable<half_ref, words&>);
    static_assert(!castable<half_ref, word_ref>);
    static_assert(!castable<word_ref, quads>);
    static_assert(!castable<bq::flexarray_ref<std::array<std::byte, 6>>, words&>);

    static_assert(castable<bq::flexarray_ref<std::byte const>, words&>);
    static_assert(castable<bq::flexarray_ref<std::uint16_t const>, word_ref>);
    static_assert(
        castable<bq::flexarray_ref<std::uint16_t const>, bq::flexarray_ref<std::uint32_t const>>);
    static_assert(castable<bq::flexarray_view<std::byte>, words&>);
    static_assert(castable<bytes, words&>);
    static_assert(castable<bytes, words>);

    words owner(2, 1);
    auto as_bytes = bq::flexarray_cast<bq::flexarray_view<std::byte>>(owner);
    std::ranges::fill(as_bytes, std::byte{0});
    BOOST_TEST((elements(owner) == std::vector<std::uint32_t>{0, 0}));
    auto wide = bq::flexarray_cast<quads>(owner);
    wide.resize(3, 0);
    BOOST_TEST(owner.size() == 6u);
}

BOOST_AUTO_TEST_CASE(byte_casts_read_representations_of_non_byte_owners) {
    bq::flexarray<float> floats(2, 1.5f);

    auto bytes = bq::flexarray_cast<bq::flexarray_view<std::byte const>>(floats);
    BOOST_TEST(bytes.size() == 8u);
    BOOST_TEST(static_cast<void const*>(bytes.data()) == static_cast<void const*>(floats.data()));
    BOOST_TEST(std::memcmp(bytes.data(), floats.data(), 8) == 0);

    auto chars = bq::flexarray_cast<bq::flexarray_view<unsigned char const>>(std::as_const(floats));
    BOOST_TEST(std::memcmp(chars.data(), floats.data(), 8) == 0);

    auto byte_ref = bq::flexarray_cast<bq::flexarray_ref<std::byte const>>(floats);
    BOOST_TEST(byte_ref.size() == 8u);
    BOOST_TEST(std::memcmp(byte_ref.data(), floats.data(), 8) == 0);

    auto copied = bq::flexarray_cast<bq::flexarray<std::uint32_t>>(byte_ref);
    BOOST_TEST(copied.size() == 2u);
    BOOST_TEST(std::memcmp(copied.data(), floats.data(), 8) == 0);
    BOOST_TEST(floats[1] == 1.5f);
}

BOOST_AUTO_TEST_CASE(retyped_ref_round_trip_preserves_representations) {
    bq::flexarray<std::uint32_t> owner(4);
    for (std::uint32_t i = 0; i != 4; ++i) {
        owner[i] = i + 1;
    }
    std::array<std::byte, 16> original;
    std::memcpy(original.data(), owner.data(), original.size());

    auto wide = bq::flexarray_cast<bq::flexarray_ref<std::uint64_t>>(owner);
    wide.resize(3);
    BOOST_TEST(owner.size() == 6u);
    auto bytes = bq::flexarray_cast<bq::flexarray_view<std::byte const>>(owner);
    BOOST_TEST(std::memcmp(bytes.data(), original.data(), original.size()) == 0);

    auto const* address = wide.data();
    wide.assign(3, 5);
    BOOST_TEST(wide.data() == address);

    auto extracted = wide.extract();
    static_assert(std::same_as<decltype(extracted), bq::flexarray<std::uint64_t>>);
    BOOST_TEST(owner.empty());
    BOOST_TEST(extracted.data() == address);
    BOOST_TEST((elements(extracted) == std::vector<std::uint64_t>{5, 5, 5}));
}

BOOST_AUTO_TEST_CASE(owners_are_copyable_and_restorable_after_structural_retyping) {
    bq::flexarray<std::uint32_t> owner(2, 0);
    auto wide = bq::flexarray_cast<bq::flexarray_ref<std::uint64_t>>(owner);
    wide.assign(2, 0x0000000100000002);
    std::array<std::byte, 16> written;
    std::memcpy(written.data(), wide.data(), written.size());

    bq::flexarray<std::uint32_t> copy(owner);
    BOOST_TEST(copy.size() == 4u);
    BOOST_TEST(std::memcmp(copy.data(), written.data(), written.size()) == 0);

    bq::flexarray<std::uint32_t> assigned;
    assigned = owner;
    BOOST_TEST(std::memcmp(assigned.data(), written.data(), written.size()) == 0);

    auto restored = bq::flexarray_cast<bq::flexarray<std::uint32_t>>(std::move(owner));
    BOOST_TEST(owner.empty());
    BOOST_TEST(restored.size() == 4u);
    BOOST_TEST(std::memcmp(restored.data(), written.data(), written.size()) == 0);

    auto rewide = bq::flexarray_cast<bq::flexarray_ref<std::uint64_t>>(restored);
    rewide.resize(1);
    restored.assign(2, 7);
    BOOST_TEST((elements(restored) == std::vector<std::uint32_t>{7, 7}));
}

BOOST_AUTO_TEST_CASE(extracting_a_retyped_ref_keeps_the_owner_bytes) {
    bq::flexarray<std::uint32_t> owner(4);
    for (std::uint32_t i = 0; i != 4; ++i) {
        owner[i] = i + 1;
    }
    std::array<std::byte, 16> original;
    std::memcpy(original.data(), owner.data(), original.size());

    auto extracted = bq::flexarray_cast<bq::flexarray_ref<std::uint64_t>>(owner).extract();
    BOOST_TEST(owner.empty());
    BOOST_TEST(extracted.size() == 2u);
    BOOST_TEST(std::memcmp(extracted.data(), original.data(), original.size()) == 0);
}

template <class A, class B>
bool same_bytes(A const& a, B const& b) {
    return a.size() * sizeof(*a.data()) == b.size() * sizeof(*b.data()) &&
           std::memcmp(a.data(), b.data(), a.size() * sizeof(*a.data())) == 0;
}

BOOST_AUTO_TEST_CASE(lvalue_owning_casts_copy_bytes_with_the_selected_allocator) {
    counting_resource resource;
    counting_resource default_resource;
    default_resource_scope scope(&default_resource);
    bq::pmr::flexarray<std::byte> bytes(heap_bytes, pmr_allocator<std::byte>(&resource));
    for (std::size_t i = 0; i != bytes.size(); ++i) {
        bytes[i] = std::byte(i + 1);
    }
    auto const* address = bytes.data();

    auto from_owner = bq::flexarray_cast<bq::pmr::flexarray<std::uint32_t, position>>(bytes);
    static_assert(std::same_as<decltype(from_owner), bq::pmr::flexarray<std::uint32_t, position>>);
    BOOST_TEST(from_owner.size() == heap_bytes / sizeof(std::uint32_t));
    BOOST_TEST(same_bytes(from_owner, bytes));
    BOOST_TEST(static_cast<void*>(from_owner.data()) != static_cast<void*>(bytes.data()));
    BOOST_TEST(from_owner.get_allocator().resource() == &resource);

    auto from_ref = bq::flexarray_cast<bq::pmr::flexarray<std::uint16_t>>(
        bq::pmr::flexarray_ref<std::byte const>(bytes));
    BOOST_TEST(from_ref.size() == heap_bytes / sizeof(std::uint16_t));
    BOOST_TEST(same_bytes(from_ref, bytes));
    BOOST_TEST(from_ref.get_allocator().resource() == &resource);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{block_call(heap_bytes),
                                                                   block_call(heap_bytes),
                                                                   block_call(heap_bytes)}));

    auto from_view = bq::flexarray_cast<bq::pmr::flexarray<std::uint32_t>>(
        bq::flexarray_view<std::byte const>(bytes));
    BOOST_TEST(same_bytes(from_view, bytes));
    BOOST_TEST(from_view.get_allocator().resource() == &default_resource);

    using wide_allocator = bq::pmr::aligned_allocator<std::uint32_t, 128>;
    auto realigned = bq::flexarray_cast<bq::flexarray<std::uint32_t, void, wide_allocator>>(bytes);
    BOOST_TEST(same_bytes(realigned, bytes));
    BOOST_TEST(realigned.get_allocator().resource() == &default_resource);
    BOOST_TEST((default_resource.allocations ==
                std::vector<resource_call>{block_call(heap_bytes), block_call(heap_bytes, 128)}));

    auto stateless = bq::flexarray_cast<bq::flexarray<std::uint64_t>>(bytes);
    BOOST_TEST(same_bytes(stateless, bytes));

    BOOST_TEST(bytes.data() == address);
    BOOST_TEST(bytes.size() == heap_bytes);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::pmr::flexarray<std::uint64_t>>(
                              bq::flexarray_view<std::byte>(bytes).first(4)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::incompatible_size));
    BOOST_TEST(default_resource.allocations.size() == 2u);
    BOOST_TEST(resource.allocations.size() == 3u);

    bq::pmr::flexarray<std::byte> empty{pmr_allocator<std::byte>(&resource)};
    auto empty_copy = bq::flexarray_cast<bq::pmr::flexarray<std::uint32_t>>(empty);
    BOOST_TEST(empty_copy.data() == nullptr);
    BOOST_TEST(resource.allocations.size() == 3u);
}

BOOST_AUTO_TEST_CASE(rvalue_owning_casts_transfer_compatible_allocations) {
    counting_resource resource;
    {
        bq::pmr::flexarray<std::byte> bytes(16, pmr_allocator<std::byte>(&resource));
        std::ranges::fill(bytes, std::byte(0));
        auto const* address = bytes.data();

        auto floats = bq::flexarray_cast<bq::pmr::flexarray<float, position>>(std::move(bytes));
        static_assert(std::same_as<decltype(floats), bq::pmr::flexarray<float, position>>);
        BOOST_TEST(static_cast<void const*>(floats.data()) == static_cast<void const*>(address));
        BOOST_TEST(floats.size() == 4u);
        BOOST_TEST(floats[3] == 0.0f);
        BOOST_TEST(floats.get_allocator().resource() == &resource);
        BOOST_TEST(bytes.empty());
        BOOST_TEST(bytes.get_allocator().resource() == &resource);
        BOOST_TEST(resource.allocations.size() == 1u);
        BOOST_TEST(resource.deallocations.empty());
    }
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{block_call(16)}));
}

BOOST_AUTO_TEST_CASE(
    rvalue_owning_casts_copy_incompatible_allocations_and_keep_sources_on_failure) {
    counting_resource resource;
    counting_resource default_resource;
    default_resource_scope scope(&default_resource);
    bq::pmr::flexarray<std::byte> bytes(heap_bytes, pmr_allocator<std::byte>(&resource));
    std::ranges::fill(bytes, std::byte(5));
    auto const* address = bytes.data();

    using wide_words =
        bq::flexarray<std::uint32_t, void, bq::pmr::aligned_allocator<std::uint32_t, 128>>;
    auto copied = bq::flexarray_cast<wide_words>(std::move(bytes));
    BOOST_TEST(copied.size() == heap_bytes / sizeof(std::uint32_t));
    BOOST_TEST(copied.get_allocator().resource() == &default_resource);
    BOOST_TEST(
        (default_resource.allocations == std::vector<resource_call>{block_call(heap_bytes, 128)}));
    BOOST_TEST(bytes.size() <= heap_bytes);

    bq::pmr::flexarray<std::byte> odd(6, pmr_allocator<std::byte>(&resource));
    address = odd.data();
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::pmr::flexarray<std::uint32_t>>(std::move(odd)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::incompatible_size));
    BOOST_TEST(odd.data() == address);
    BOOST_TEST(odd.size() == 6u);

    switchable_resource failing{true};
    default_resource_scope failing_scope(&failing);
    bq::pmr::flexarray<std::byte> kept(heap_bytes, pmr_allocator<std::byte>(&resource));
    address = kept.data();
    BOOST_CHECK_THROW(bq::flexarray_cast<wide_words>(std::move(kept)), std::bad_alloc);
    BOOST_TEST(kept.data() == address);
    BOOST_TEST(kept.size() == heap_bytes);
}

BOOST_AUTO_TEST_CASE(fancy_pointer_handles_survive_retyping_round_trips) {
    ticket_arena arena;
    {
        using bytes_type = bq::flexarray<std::byte, void, ticket_allocator<std::byte>>;
        using words_type = bq::flexarray<std::uint32_t, position, ticket_allocator<std::uint32_t>>;
        using words_ref =
            bq::flexarray_ref<std::uint32_t, position, ticket_allocator<std::uint32_t>>;

        bytes_type bytes(ticket_heap_ints * sizeof(std::uint32_t),
                         ticket_allocator<std::byte>(arena));
        auto ref = bq::flexarray_cast<words_ref>(bytes);
        ref.assign(ticket_heap_ints + 1, 9);
        BOOST_TEST(bytes.size() == (ticket_heap_ints + 1) * sizeof(std::uint32_t));

        auto words = bq::flexarray_cast<words_type>(std::move(bytes));
        BOOST_TEST(bytes.empty());
        BOOST_TEST((elements(words) == std::vector<std::uint32_t>(ticket_heap_ints + 1, 9)));
        BOOST_TEST(words.get_allocator().arena() == &arena);

        auto copy = bq::flexarray_cast<bytes_type>(words);
        BOOST_TEST(copy.get_allocator().arena() == &arena);
        BOOST_TEST(copy.size() == (ticket_heap_ints + 1) * sizeof(std::uint32_t));

        auto restored = bq::flexarray_cast<bytes_type>(std::move(words));
        BOOST_TEST(words.empty());
        BOOST_TEST(restored.size() == (ticket_heap_ints + 1) * sizeof(std::uint32_t));
        BOOST_TEST(arena.outstanding.size() == 2u);
    }
    BOOST_TEST(arena.allocations == 3u);
    BOOST_TEST(arena.outstanding.empty());
    BOOST_TEST(arena.mismatched_releases == 0u);
}

BOOST_AUTO_TEST_CASE(checked_cast_returns_the_failures_that_the_public_cast_throws) {
    using bq::detail::flexarray::checked_cast;
    using words = bq::flexarray_view<std::uint32_t>;
    using halves = bq::flexarray_view<std::uint16_t>;
    bq::flexarray<std::byte> bytes(heap_bytes + 2);

    auto succeeded = checked_cast<halves>(bytes);
    static_assert(std::same_as<decltype(succeeded),
                               std::expected<halves, bq::detail::flexarray_cast_failure>>);
    BOOST_TEST(succeeded.has_value());
    BOOST_TEST(succeeded->size() == (heap_bytes + 2) / sizeof(std::uint16_t));

    auto size = checked_cast<words>(bytes);
    BOOST_TEST(!size.has_value());
    BOOST_TEST((size.error().reason == bq::flexarray_cast_errc::incompatible_size));
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<words>(bytes), bq::flexarray_cast_error,
                          cast_fails_with(size.error().reason));

    auto alignment = checked_cast<halves>(bq::flexarray_view<std::byte>(bytes).subspan(1, 2));
    BOOST_TEST(!alignment.has_value());
    BOOST_TEST((alignment.error().reason == bq::flexarray_cast_errc::insufficient_alignment));

    switchable_resource failing{true};
    default_resource_scope scope(&failing);
    BOOST_CHECK_THROW(std::ignore = checked_cast<bq::pmr::flexarray<std::uint16_t>>(bytes),
                      std::bad_alloc);
    BOOST_CHECK_THROW(bq::flexarray_cast<bq::pmr::flexarray<std::uint16_t>>(bytes), std::bad_alloc);
}

BOOST_AUTO_TEST_CASE(retags_owners_by_transfer_or_copy) {
    counting_resource resource;
    using positions = bq::pmr::flexarray<int, position>;
    using normals = bq::pmr::flexarray<int, normal>;
    positions source(std::from_range, counting_from(1, heap_ints), pmr_allocator<int>(&resource));
    auto const* address = source.data();

    auto same_tag = bq::flexarray_cast<positions>(source);
    BOOST_TEST((same_tag == source));
    BOOST_TEST(same_tag.data() != address);

    positions const& constant = source;
    auto from_const = bq::flexarray_cast<normals>(std::move(constant));
    BOOST_TEST(source.data() == address);
    BOOST_TEST((elements(from_const) == counting_from(1, heap_ints)));

    auto moved = bq::flexarray_cast<normals>(std::move(source));
    BOOST_TEST(moved.data() == address);
    BOOST_TEST(source.empty());
    BOOST_TEST(resource.allocations.size() == 3u);

    static_assert(castable<normals, positions>);
    static_assert(castable<normals, positions const&&>);
    static_assert(castable<normals, bq::flexarray_view<int const, position>>);
    static_assert(!castable<normals, std::vector<int>&>);
    static_assert(!std::is_constructible_v<normals, positions&>);
}

BOOST_AUTO_TEST_SUITE_END()

namespace {

struct vec3 {
    float x;
    float y;
    float z;
};

struct alignas(16) quad {
    std::byte bytes[16];
};

struct sixteen_bytes {
    std::byte bytes[16];
};

template <class T>
using pmr_array = bq::pmr::flexarray<T>;

template <class T>
pmr_array<T> pmr_filled(counting_resource& resource, std::size_t count, T value) {
    return pmr_array<T>(count, value, pmr_allocator<T>(&resource));
}

template <class Array>
bool stored_inline(Array const& array) {
    auto const* first = reinterpret_cast<std::byte const*>(&array);
    auto const* data = reinterpret_cast<std::byte const*>(array.data());
    return data >= first && data + array.size_bytes() <= first + sizeof(Array);
}

template <class Array>
bool aligned_like_owner(Array const& array) {
    return aligned_to(array.data(), alignof(Array));
}

template <class Array, class... Args>
class owner_at_offset {
public:
    owner_at_offset(std::size_t alignment_steps, Args... args)
        : array_(std::construct_at(
              reinterpret_cast<Array*>(buffer_ + alignment_steps * alignof(Array)), args...)) {}

    owner_at_offset(owner_at_offset const&) = delete;
    owner_at_offset& operator=(owner_at_offset const&) = delete;

    ~owner_at_offset() { std::destroy_at(array_); }

    Array& operator*() const noexcept { return *array_; }
    Array* operator->() const noexcept { return array_; }

private:
    alignas(64) std::byte buffer_[sizeof(Array) + 64];
    Array* array_;
};

auto fails_at(int index) {
    return [index](int i) {
        if (i == index) {
            throw std::runtime_error("range failure");
        }
        return static_cast<std::byte>(i);
    };
}

} // namespace

BOOST_AUTO_TEST_SUITE(flexarray_small_buffer)

BOOST_AUTO_TEST_CASE(stateless_byte_owner_keeps_its_size_and_stays_smaller_than_pmr) {
    static_assert(sizeof(bq::flexarray<std::byte>) == sizeof(void*) + sizeof(std::size_t));
    static_assert(sizeof(bq::flexarray<std::byte>) < sizeof(bq::pmr::flexarray<std::byte>));
    static_assert(sizeof(bq::pmr::flexarray<std::byte>) ==
                  sizeof(void*) + sizeof(std::size_t) + sizeof(std::pmr::memory_resource*));
    static_assert(sizeof(bq::doc) < sizeof(bq::pmr::doc));
}

BOOST_AUTO_TEST_CASE(short_byte_arrays_allocate_nothing) {
    counting_resource resource;
    {
        auto array = pmr_filled(resource, inline_capacity_bytes, std::byte{7});
        BOOST_TEST(array.size() == inline_capacity_bytes);
        BOOST_TEST(array.data() != nullptr);
        BOOST_TEST(stored_inline(array));
        BOOST_TEST(std::ranges::all_of(array, [](std::byte b) { return b == std::byte{7}; }));
    }
    BOOST_TEST(resource.allocations.empty());
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE(one_byte_past_the_buffer_allocates_once_from_the_allocator) {
    counting_resource resource;
    {
        auto array = pmr_filled(resource, inline_capacity_bytes + 1, std::byte{7});
        BOOST_TEST(!stored_inline(array));
        BOOST_TEST(aligned_to(array.data(), block_alignment(inline_capacity_bytes + 1)));
        BOOST_TEST((resource.allocations ==
                    std::vector<resource_call>{block_call(inline_capacity_bytes + 1)}));
    }
    BOOST_TEST((resource.deallocations ==
                std::vector<resource_call>{block_call(inline_capacity_bytes + 1)}));
}

BOOST_AUTO_TEST_CASE(empty_owners_have_null_data_and_allocate_nothing) {
    counting_resource resource;
    auto array = pmr_filled(resource, 0, std::byte{});
    BOOST_TEST(array.data() == nullptr);
    array.resize(3);
    BOOST_TEST(array.data() != nullptr);
    array.clear();
    BOOST_TEST(array.empty());
    BOOST_TEST(array.data() == nullptr);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(typed_inline_capacity_is_whatever_fits_at_owner_alignment) {
    counting_resource resource;
    auto ints = pmr_filled(resource, 3, 1);
    auto doubles = pmr_filled(resource, 1, 1.0);
    BOOST_TEST(stored_inline(ints));
    BOOST_TEST(stored_inline(doubles));
    BOOST_TEST(resource.allocations.empty());

    auto more_ints = pmr_filled(resource, 4, 1);
    auto more_doubles = pmr_filled(resource, 2, 1.0);
    auto wide = pmr_array<sixteen_bytes>(1, pmr_allocator<sixteen_bytes>(&resource));
    BOOST_TEST((resource.allocations ==
                std::vector<resource_call>{block_call(16), block_call(16), block_call(16)}));
}

BOOST_AUTO_TEST_CASE(elements_stricter_than_the_owner_alignment_are_never_inline) {
    ticket_arena arena;
    using bytes = bq::flexarray<std::byte, void, ticket_allocator<std::byte>>;
    using quads = bq::flexarray<quad, void, ticket_allocator<quad>>;
    static_assert(alignof(quads) < alignof(quad));
    {
        bytes small(sizeof(quad) + 4, ticket_allocator<std::byte>(arena));
        BOOST_TEST(stored_inline(small));
        quads one(1, ticket_allocator<quad>(arena));
        BOOST_TEST(!stored_inline(one));
        BOOST_TEST(aligned_to(one.data(), alignof(quad)));
        BOOST_TEST(arena.allocations == 1u);
    }
    BOOST_TEST(arena.outstanding.empty());
}

BOOST_AUTO_TEST_CASE(inline_addresses_keep_the_owner_alignment_wherever_the_owner_lives) {
    for (std::size_t steps = 0; steps != 4; ++steps) {
        owner_at_offset<bq::flexarray<std::byte>, std::size_t> bytes(steps, 12);
        BOOST_TEST(stored_inline(*bytes));
        BOOST_TEST(aligned_like_owner(*bytes));

        auto view = bq::flexarray_cast<bq::flexarray_view<vec3 const>>(*bytes);
        BOOST_TEST(view.size() == 1u);
        BOOST_TEST(view.size_bytes() == 12u);
        static_assert(alignof(vec3) == 4);

        owner_at_offset<bq::flexarray<std::uint16_t>, std::size_t> halves(steps, 7);
        BOOST_TEST(stored_inline(*halves));
        BOOST_TEST(aligned_like_owner(*halves));

        owner_at_offset<bq::pmr::flexarray<float>, std::size_t> floats(steps, 3);
        BOOST_TEST(stored_inline(*floats));
        BOOST_TEST(aligned_like_owner(*floats));
    }
}

BOOST_AUTO_TEST_CASE(offset_subviews_of_inline_storage_fail_alignment_checks) {
    bq::flexarray<std::byte> bytes(12);
    bq::flexarray_view<std::byte> view = bytes;
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::flexarray_view<float>>(view.subspan(1, 8)),
                          bq::flexarray_cast_error,
                          cast_fails_with(bq::flexarray_cast_errc::insufficient_alignment));
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<float>>(view.subspan(4, 8)).size() == 2u);
}

BOOST_AUTO_TEST_CASE(borrows_that_the_inline_address_cannot_support_fail_without_change) {
    ticket_arena arena;
    using bytes = bq::flexarray<std::byte, void, ticket_allocator<std::byte>>;
    using quad_ref = bq::flexarray_ref<quad, void, ticket_allocator<quad>>;
    using quads = bq::flexarray<quad, void, ticket_allocator<quad>>;
    using offset_bytes_owner =
        owner_at_offset<bytes, std::size_t, std::byte, ticket_allocator<std::byte>>;
    static_assert(alignof(bytes) == 8);

    offset_bytes_owner owner(1, sizeof(quad), std::byte{3}, ticket_allocator<std::byte>(arena));
    BOOST_TEST(stored_inline(*owner));
    BOOST_TEST(!aligned_to(owner->data(), alignof(quad)));
    auto const* address = owner->data();
    auto const failed = cast_fails_with(bq::flexarray_cast_errc::insufficient_alignment);

    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<bq::flexarray_view<quad>>(*owner),
                          bq::flexarray_cast_error, failed);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<quad_ref>(*owner), bq::flexarray_cast_error, failed);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<quads>(std::move(*owner)), bq::flexarray_cast_error,
                          failed);
    BOOST_TEST(owner->data() == address);
    BOOST_TEST(owner->size() == sizeof(quad));
    BOOST_TEST(std::ranges::all_of(*owner, [](std::byte b) { return b == std::byte{3}; }));

    offset_bytes_owner aligned(2, sizeof(quad), std::byte{3}, ticket_allocator<std::byte>(arena));
    BOOST_TEST(aligned_to(aligned->data(), alignof(quad)));
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<quad>>(*aligned).size() == 1u);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<quad_ref>(*aligned), bq::flexarray_cast_error, failed);
    BOOST_CHECK_EXCEPTION(bq::flexarray_cast<quads>(std::move(*aligned)), bq::flexarray_cast_error,
                          failed);
    BOOST_TEST(aligned->size() == sizeof(quad));
    BOOST_TEST(arena.allocations == 0u);

    auto copy = bq::flexarray_cast<quads>(*owner);
    BOOST_TEST(copy.size() == 1u);
    BOOST_TEST(aligned_to(copy.data(), alignof(quad)));
    BOOST_TEST((bytes_of(copy) == bytes_of(*owner)));
}

BOOST_AUTO_TEST_CASE(owning_reads_of_inline_storage_copy_without_heap_alignment) {
    counting_resource resource;
    default_resource_scope scope(&resource);
    owner_at_offset<bq::flexarray<std::byte>, std::size_t, std::byte> offset_bytes(1, 12,
                                                                                   std::byte{1});
    auto& bytes = *offset_bytes;
    BOOST_TEST(!aligned_to(bytes.data(), 64));
    auto floats = bq::flexarray_cast<pmr_array<float>>(bytes);
    BOOST_TEST(floats.size() == 3u);
    BOOST_TEST((bytes_of(floats) == bytes_of(bytes)));
    auto text = bq::flexarray_cast<bq::flexarray<char>>(bytes);
    BOOST_TEST(text.size() == 12u);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(heap_storage_keeps_the_allocator_alignment_for_borrows) {
    bq::flexarray<std::byte> bytes(64);
    BOOST_TEST(aligned_to(bytes.data(), 64));
    struct alignas(64) line {
        std::byte bytes[64];
    };
    BOOST_TEST(bq::flexarray_cast<bq::flexarray_view<line>>(bytes).size() == 1u);
}

BOOST_AUTO_TEST_CASE(failed_growth_out_of_the_buffer_leaves_the_owner_unchanged) {
    switchable_resource resource;
    bq::pmr::flexarray<std::byte> array(10, std::byte{5}, pmr_allocator<std::byte>(&resource));
    auto const* address = array.data();
    auto const before = bytes_of(array);
    resource.failing = true;

    BOOST_CHECK_THROW(array.resize(16), std::bad_alloc);
    BOOST_CHECK_THROW(array.assign(20, std::byte{1}), std::bad_alloc);
    BOOST_CHECK_THROW(bq::pmr::flexarray_ref<std::byte>(array).resize(32), std::bad_alloc);
    BOOST_TEST(array.data() == address);
    BOOST_TEST((bytes_of(array) == before));

    resource.failing = false;
    BOOST_CHECK_THROW(
        array.assign_range(std::views::iota(0, 20) | std::views::transform(fails_at(17))),
        std::runtime_error);
    BOOST_TEST(array.data() == address);
    BOOST_TEST((bytes_of(array) == before));
}

BOOST_AUTO_TEST_CASE(failed_writes_into_the_buffer_leave_the_owner_unchanged) {
    counting_resource resource;
    auto inline_array = pmr_filled(resource, 10, std::byte{5});
    auto heap_array = pmr_filled(resource, 20, std::byte{6});
    auto const inline_before = bytes_of(inline_array);
    auto const heap_before = bytes_of(heap_array);
    auto const* heap_address = heap_array.data();

    auto const throwing = std::views::iota(0, 5) | std::views::transform(fails_at(3));
    BOOST_CHECK_THROW(inline_array.assign_range(throwing), std::runtime_error);
    BOOST_CHECK_THROW(heap_array.assign_range(throwing), std::runtime_error);
    BOOST_TEST((bytes_of(inline_array) == inline_before));
    BOOST_TEST((bytes_of(heap_array) == heap_before));
    BOOST_TEST(heap_array.data() == heap_address);
    BOOST_TEST(resource.live() == 1u);
}

BOOST_AUTO_TEST_CASE(shrinking_into_the_buffer_releases_the_heap_block) {
    counting_resource resource;
    pmr_array<std::byte> array(std::from_range,
                               std::views::iota(0, 20) | std::views::transform([](int i) {
                                   return static_cast<std::byte>(i);
                               }),
                               pmr_allocator<std::byte>(&resource));
    array.resize(5);
    BOOST_TEST(stored_inline(array));
    BOOST_TEST((bytes_of(array) == std::vector<std::byte>{std::byte{0}, std::byte{1}, std::byte{2},
                                                          std::byte{3}, std::byte{4}}));
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{block_call(20)}));
    BOOST_TEST(resource.live() == 0u);

    array.resize(16);
    array.resize(15, std::byte{9});
    BOOST_TEST(stored_inline(array));
    BOOST_TEST(resource.live() == 0u);
    BOOST_TEST((array[4] == std::byte{4}));
}

BOOST_AUTO_TEST_CASE(same_size_heap_replacement_writes_in_place) {
    counting_resource resource;
    auto array = pmr_filled(resource, 20, std::byte{1});
    auto const* address = array.data();
    array.assign(20, std::byte{2});
    array.assign_range(std::vector<std::byte>(20, std::byte{3}));
    BOOST_TEST(array.data() == address);
    BOOST_TEST((array[19] == std::byte{3}));
    BOOST_TEST(resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(moving_inline_arrays_allocates_nothing_and_empties_the_source) {
    counting_resource resource;
    counting_resource other_resource;
    auto source = pmr_filled(resource, 3, 7);

    auto moved = std::move(source);
    BOOST_TEST(source.empty());
    BOOST_TEST(source.data() == nullptr);
    BOOST_TEST(stored_inline(moved));
    BOOST_TEST((elements(moved) == std::vector<int>{7, 7, 7}));

    auto small = pmr_filled(resource, 3, 7);
    pmr_array<int> assigned{pmr_allocator<int>(&resource)};
    assigned = std::move(small);
    BOOST_TEST(small.data() == nullptr);
    BOOST_TEST(stored_inline(assigned));
    BOOST_TEST((elements(assigned) == std::vector<int>{7, 7, 7}));

    pmr_array<int> extended(std::move(assigned), pmr_allocator<int>(&other_resource));
    BOOST_TEST((elements(extended) == std::vector<int>{7, 7, 7}));
    BOOST_TEST(extended.get_allocator().resource() == &other_resource);
    BOOST_TEST(resource.allocations.empty());
    BOOST_TEST(other_resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(copies_follow_the_existing_allocator_rules) {
    counting_resource resource;
    counting_resource default_resource;
    default_resource_scope scope(&default_resource);

    auto small = pmr_filled(resource, 3, 2);
    pmr_array<int> copied(small);
    BOOST_TEST(copied.get_allocator().resource() == &default_resource);
    BOOST_TEST((copied == small));

    auto large = pmr_filled(resource, 8, 2);
    pmr_array<int> large_copy(large);
    BOOST_TEST((default_resource.allocations == std::vector<resource_call>{block_call(32)}));

    pmr_array<int> target{pmr_allocator<int>(&default_resource)};
    target = small;
    BOOST_TEST(target.get_allocator().resource() == &default_resource);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{block_call(32)}));
    BOOST_TEST(default_resource.allocations.size() == 1u);

    counting_resource left_resource;
    counting_resource right_resource;
    using array = bq::flexarray<int, void, propagating_allocator<int>>;
    array left(2, 1, propagating_allocator<int>(left_resource));
    array right{propagating_allocator<int>(right_resource)};
    right = left;
    BOOST_TEST(right.get_allocator().resource() == &left_resource);
    BOOST_TEST(left_resource.allocations.empty());
    BOOST_TEST(right_resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(refs_follow_the_owner_between_buffer_and_heap) {
    counting_resource resource;
    auto owner = pmr_filled(resource, 2, std::byte{1});
    bq::pmr::flexarray_ref<std::byte> ref = owner;

    ref.resize(40, std::byte{2});
    BOOST_TEST(ref.data() == owner.data());
    BOOST_TEST(!stored_inline(owner));
    BOOST_TEST(owner.size() == 40u);
    BOOST_TEST((owner[0] == std::byte{1}));

    ref.resize(3);
    BOOST_TEST(stored_inline(owner));
    BOOST_TEST(ref.data() == owner.data());
    ref[2] = std::byte{9};
    BOOST_TEST((owner[2] == std::byte{9}));
    BOOST_TEST(resource.live() == 0u);
}

BOOST_AUTO_TEST_CASE(extracting_inline_storage_moves_bytes_and_empties_the_owner) {
    counting_resource resource;
    auto owner = pmr_filled(resource, 3, 4);
    auto taken = bq::pmr::flexarray_ref<int>(owner).extract();
    BOOST_TEST(owner.empty());
    BOOST_TEST(owner.data() == nullptr);
    BOOST_TEST(owner.get_allocator().resource() == &resource);
    BOOST_TEST(taken.get_allocator().resource() == &resource);
    BOOST_TEST(stored_inline(taken));
    BOOST_TEST((elements(taken) == std::vector<int>{4, 4, 4}));
    BOOST_TEST(resource.allocations.empty());
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE(casts_of_inline_arrays_follow_copy_and_transfer_rules) {
    counting_resource resource;
    auto bytes = pmr_filled(resource, 12, std::byte{0});
    std::array const values{1.0f, 2.0f, 3.0f};
    std::ranges::copy(std::as_bytes(std::span(values)), bytes.begin());

    auto copied = bq::flexarray_cast<pmr_array<float>>(bytes);
    BOOST_TEST((elements(copied) == std::vector<float>{1.0f, 2.0f, 3.0f}));
    BOOST_TEST(copied.get_allocator().resource() == &resource);

    auto transferred = bq::flexarray_cast<bq::pmr::flexarray<float, position>>(std::move(bytes));
    BOOST_TEST(bytes.empty());
    BOOST_TEST(bytes.data() == nullptr);
    BOOST_TEST(stored_inline(transferred));
    BOOST_TEST((elements(transferred) == std::vector<float>{1.0f, 2.0f, 3.0f}));
    static_assert(std::same_as<decltype(transferred)::tag_type, position>);

    auto ref = bq::flexarray_cast<bq::pmr::flexarray_ref<std::uint32_t, position>>(transferred);
    ref.resize(1);
    BOOST_TEST(transferred.size() == 1u);
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(views_taken_before_leaving_the_buffer_see_a_reallocation) {
    counting_resource resource;
    auto owner = pmr_filled(resource, 4, std::byte{1});
    bq::flexarray_view<std::byte> before = owner;
    BOOST_TEST(before.data() == owner.data());
    owner.resize(32);
    BOOST_TEST(before.data() != owner.data());
    bq::flexarray_view<std::byte> after = owner;
    BOOST_TEST(after.size() == 32u);
    BOOST_TEST((after[0] == std::byte{1}));
}

BOOST_AUTO_TEST_CASE(fancy_pointer_heap_paths_keep_handles_and_extents) {
    ticket_arena arena;
    {
        using array = bq::flexarray<std::byte, void, ticket_allocator<std::byte>>;
        array small(10, std::byte{1}, ticket_allocator<std::byte>(arena));
        array large(40, std::byte{2}, ticket_allocator<std::byte>(arena));
        BOOST_TEST(arena.allocations == 1u);
        large.resize(5);
        BOOST_TEST(arena.outstanding.empty());
        small.resize(50, std::byte{3});
        swap(small, large);
        BOOST_TEST(large.size() == 50u);
        BOOST_TEST(small.size() == 5u);
        array moved(std::move(large));
        array copy(moved);
        BOOST_TEST(arena.outstanding.size() == 2u);
    }
    BOOST_TEST(arena.outstanding.empty());
    BOOST_TEST(arena.mismatched_releases == 0u);

    counting_resource resource;
    {
        using array = bq::flexarray<std::byte, void, resource_allocator<std::byte, false>>;
        array small(15, resource_allocator<std::byte, false>(resource));
        array large(17, resource_allocator<std::byte, false>(resource));
        BOOST_TEST((resource.allocations == std::vector<resource_call>{{17, 64}}));
    }
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{{17, 64}}));
}

BOOST_AUTO_TEST_CASE(swapping_inline_arrays_allocates_nothing) {
    counting_resource resource;
    auto a = pmr_filled(resource, 2, 1);
    auto b = pmr_filled(resource, 3, 2);
    bq::pmr::flexarray_ref<int> a_ref = a;
    a.swap(b);
    BOOST_TEST((elements(a) == std::vector<int>{2, 2, 2}));
    BOOST_TEST((elements(b) == std::vector<int>{1, 1}));
    BOOST_TEST(a_ref.data() == a.data());
    BOOST_TEST(a_ref.size() == 3u);
    BOOST_TEST(stored_inline(a));
    BOOST_TEST(stored_inline(b));
    BOOST_TEST(resource.allocations.empty());
}

BOOST_AUTO_TEST_CASE(swapping_inline_and_heap_arrays_moves_heap_elements_with_their_owner) {
    counting_resource resource;
    auto small = pmr_filled(resource, 2, 1);
    auto large = pmr_filled(resource, 10, 2);
    int* heap_elements = large.data();
    bq::flexarray_view<int> heap_view = large;
    bq::pmr::flexarray_ref<int> small_ref = small;

    swap(small, large);
    BOOST_TEST(small.data() == heap_elements);
    BOOST_TEST(heap_view.data() == small.data());
    BOOST_TEST(heap_view[9] == 2);
    BOOST_TEST(small_ref.size() == 10u);
    BOOST_TEST(stored_inline(large));
    BOOST_TEST((elements(large) == std::vector<int>{1, 1}));
    bq::flexarray_view<int> reacquired = large;
    BOOST_TEST(reacquired[1] == 1);

    swap(small, large);
    BOOST_TEST(large.data() == heap_elements);
    BOOST_TEST((elements(small) == std::vector<int>{1, 1}));
    BOOST_TEST(resource.allocations.size() == 1u);
}

BOOST_AUTO_TEST_CASE(swapping_heap_arrays_keeps_element_addresses) {
    counting_resource resource;
    auto a = pmr_filled(resource, 10, 1);
    auto b = pmr_filled(resource, 12, 2);
    int* a_elements = a.data();
    int* b_elements = b.data();
    a.swap(b);
    BOOST_TEST(a.data() == b_elements);
    BOOST_TEST(b.data() == a_elements);
    BOOST_TEST(resource.allocations.size() == 2u);
}

BOOST_AUTO_TEST_CASE(self_and_overlapping_assignment_keep_their_results) {
    counting_resource resource;
    pmr_array<std::byte> array(std::from_range,
                               std::views::iota(0, 20) | std::views::transform([](int i) {
                                   return static_cast<std::byte>(i);
                               }),
                               pmr_allocator<std::byte>(&resource));
    auto& self = array;
    array = self;
    BOOST_TEST(array.size() == 20u);

    array.assign_range(std::span(array).subspan(2, 10));
    BOOST_TEST(stored_inline(array));
    BOOST_TEST(array.size() == 10u);
    BOOST_TEST((array[0] == std::byte{2}));
    BOOST_TEST((array[9] == std::byte{11}));

    array.assign_range(std::span(array).subspan(1, 6));
    BOOST_TEST(array.size() == 6u);
    BOOST_TEST((array[0] == std::byte{3}));
    BOOST_TEST((array[5] == std::byte{8}));

    array.assign_range(std::span(array).subspan(0, 6));
    BOOST_TEST((array[5] == std::byte{8}));
    array = self;
    BOOST_TEST(array.size() == 6u);
    BOOST_TEST(resource.live() == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
