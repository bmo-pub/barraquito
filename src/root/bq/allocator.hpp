#pragma once

#include <bq/detail/config.hpp>

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

namespace bq {

template <class A>
struct allocator_traits : std::allocator_traits<A> {
    static constexpr bool is_type_agnostic = false;
};

namespace detail::allocator {

template <class T, std::size_t Alignment>
concept supported_alignment =
    std::is_object_v<T> && !std::is_const_v<T> && !std::is_volatile_v<T> &&
    std::has_single_bit(Alignment) && Alignment % alignof(T) == 0;

template <class T>
constexpr std::size_t max_count = std::numeric_limits<std::size_t>::max() / sizeof(T);

template <class T>
std::size_t byte_extent(std::size_t n) {
    if (n > max_count<T>) {
        throw std::bad_array_new_length();
    }
    return n * sizeof(T);
}

template <std::size_t Alignment>
constexpr std::size_t block_alignment(std::size_t bytes) noexcept {
    return bytes == 0 ? Alignment : std::min(Alignment, std::bit_floor(bytes));
}

template <class A>
concept allocator_structure =
    std::is_object_v<A> && !std::is_const_v<A> && !std::is_volatile_v<A> &&
    requires { typename A::value_type; } &&
    requires(A& a, std::allocator_traits<A>::pointer p, std::allocator_traits<A>::size_type n) {
        requires std::same_as<
            typename std::allocator_traits<A>::template rebind_alloc<typename A::value_type>, A>;
        { a.allocate(n) } -> std::same_as<decltype(p)>;
        a.deallocate(p, n);
    };

template <class A>
concept declares_type_agnostic = requires {
    requires std::same_as<decltype(allocator_traits<A>::is_type_agnostic), bool const>;
    requires allocator_traits<A>::is_type_agnostic;
};

template <class A>
concept standard_traits_interface =
    requires(A& a, std::allocator_traits<A>::pointer p, std::allocator_traits<A>::size_type n) {
        requires std::same_as<typename allocator_traits<A>::allocator_type, A>;
        requires std::same_as<typename allocator_traits<A>::value_type, typename A::value_type>;
        requires std::same_as<typename allocator_traits<A>::pointer, decltype(p)>;
        requires std::same_as<typename allocator_traits<A>::size_type, decltype(n)>;
        requires std::same_as<
            typename allocator_traits<A>::template rebind_alloc<typename A::value_type>, A>;
        { allocator_traits<A>::allocate(a, n) } -> std::same_as<decltype(p)>;
        allocator_traits<A>::deallocate(a, p, n);
    };

template <class A>
concept fixed_alignment = requires {
    requires std::same_as<decltype(allocator_traits<A>::alignment), std::size_t const>;
    typename std::integral_constant<std::size_t, allocator_traits<A>::alignment>;
} && supported_alignment<typename A::value_type, allocator_traits<A>::alignment>;

template <class A>
concept own_pointer_conversion = requires(std::allocator_traits<A>::pointer p) {
    {
        allocator_traits<A>::template rebind_pointer<typename A::value_type>(p)
    } noexcept -> std::same_as<decltype(p)>;
};

template <template <class, std::size_t> class Family, class T, std::size_t Alignment>
struct aligned_allocator_base {
    using value_type = T;
    using pointer = T*;
    using const_pointer = T const*;
    using size_type = std::size_t;
    using difference_type = std::ptrdiff_t;

    template <class U>
        requires supported_alignment<U, Alignment>
    struct rebind {
        using other = Family<U, Alignment>;
    };

    static constexpr std::size_t max_size() noexcept { return max_count<T>; }
};

template <class A>
struct aligned_allocator_traits;

template <template <class, std::size_t> class Family, class T, std::size_t Alignment>
struct aligned_allocator_traits<Family<T, Alignment>>
    : std::allocator_traits<Family<T, Alignment>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = Alignment;

    template <class U>
        requires supported_alignment<U, Alignment>
    static U* rebind_pointer(T* p) noexcept {
        return reinterpret_cast<U*>(p);
    }
};

template <class A>
concept type_agnostic_instance =
    allocator_structure<A> && declares_type_agnostic<A> && standard_traits_interface<A> &&
    fixed_alignment<A> && own_pointer_conversion<A>;

template <class A>
using byte_rebind = std::allocator_traits<A>::template rebind_alloc<std::byte>;

template <class A>
concept type_agnostic_family =
    type_agnostic_instance<byte_rebind<A>> &&
    allocator_traits<byte_rebind<A>>::alignment == allocator_traits<A>::alignment &&
    std::constructible_from<byte_rebind<A>, A const&> &&
    std::constructible_from<A, byte_rebind<A> const&> &&
    std::same_as<typename std::allocator_traits<byte_rebind<A>>::template rebind_alloc<
                     typename A::value_type>,
                 A>;

} // namespace detail::allocator

template <class A>
concept type_agnostic_allocator =
    detail::allocator::type_agnostic_instance<A> && detail::allocator::type_agnostic_family<A>;

template <class T, std::size_t Alignment = 64>
    requires detail::allocator::supported_alignment<T, Alignment>
class aligned_allocator
    : public detail::allocator::aligned_allocator_base<aligned_allocator, T, Alignment> {
public:
    using is_always_equal = std::true_type;
    using propagate_on_container_copy_assignment = std::false_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap = std::false_type;

    aligned_allocator() = default;

    template <class U>
    aligned_allocator(aligned_allocator<U, Alignment> const&) noexcept {}

    T* allocate(std::size_t n) {
        std::size_t const bytes = detail::allocator::byte_extent<T>(n);
        std::size_t const alignment = detail::allocator::block_alignment<Alignment>(bytes);
        if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
            return static_cast<T*>(::operator new(bytes));
        }
        return static_cast<T*>(::operator new(bytes, std::align_val_t{alignment}));
    }

    void deallocate(T* p, std::size_t n) noexcept {
        std::size_t const alignment = detail::allocator::block_alignment<Alignment>(n * sizeof(T));
        if (alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) {
            ::operator delete(p);
        } else {
            ::operator delete(p, std::align_val_t{alignment});
        }
    }

    template <class U>
    friend constexpr bool operator==(aligned_allocator, aligned_allocator<U, Alignment>) noexcept {
        return true;
    }
};

namespace pmr {

template <class T, std::size_t Alignment = 64>
    requires detail::allocator::supported_alignment<T, Alignment>
class aligned_allocator
    : public detail::allocator::aligned_allocator_base<aligned_allocator, T, Alignment> {
public:
    using is_always_equal = std::false_type;
    using propagate_on_container_copy_assignment = std::false_type;
    using propagate_on_container_move_assignment = std::false_type;
    using propagate_on_container_swap = std::false_type;

    aligned_allocator() noexcept : resource_(std::pmr::get_default_resource()) {}

    explicit aligned_allocator(std::pmr::memory_resource* resource) noexcept
        : resource_(resource) {}

    template <class U>
    aligned_allocator(aligned_allocator<U, Alignment> const& other) noexcept
        : resource_(other.resource()) {}

    template <class U>
    aligned_allocator(std::pmr::polymorphic_allocator<U> const& other) noexcept
        : resource_(other.resource()) {}

    aligned_allocator select_on_container_copy_construction() const noexcept { return {}; }

    std::pmr::memory_resource* resource() const noexcept { return resource_; }

    T* allocate(std::size_t n) {
        std::size_t const bytes = detail::allocator::byte_extent<T>(n);
        return static_cast<T*>(
            resource_->allocate(bytes, detail::allocator::block_alignment<Alignment>(bytes)));
    }

    void deallocate(T* p, std::size_t n) noexcept {
        std::size_t const bytes = n * sizeof(T);
        resource_->deallocate(p, bytes, detail::allocator::block_alignment<Alignment>(bytes));
    }

    template <class U>
    friend bool operator==(aligned_allocator const& a,
                           aligned_allocator<U, Alignment> const& b) noexcept {
        return *a.resource() == *b.resource();
    }

private:
    std::pmr::memory_resource* resource_;
};

} // namespace pmr

namespace detail::allocator {

template <class A>
inline constexpr bool pmr_family = false;

template <class T>
inline constexpr bool pmr_family<std::pmr::polymorphic_allocator<T>> = true;

template <class T, std::size_t Alignment>
inline constexpr bool pmr_family<pmr::aligned_allocator<T, Alignment>> = true;

// An exact type match, because a derived resource can override `do_deallocate`. Compared by
// address: a duplicate `type_info` (across shared libraries) only makes this false, which is safe.
BQ_NOINLINE inline bool ignores_deallocation(std::pmr::memory_resource* resource) noexcept {
    return &typeid(*resource) == &typeid(std::pmr::monotonic_buffer_resource);
}

} // namespace detail::allocator

namespace pmr {

// `true` means that destroying a `T` only returns memory to its `pmr`-family allocator, so the
// destructor walk can be skipped when that allocator ignores deallocation.
template <class T>
inline constexpr bool releasable = std::is_trivially_destructible_v<T>;

template <class C, class Traits, class A>
inline constexpr bool releasable<std::basic_string<C, Traits, A>> =
    detail::allocator::pmr_family<A>;

template <class T, class A>
inline constexpr bool releasable<std::vector<T, A>> =
    detail::allocator::pmr_family<A> && std::is_trivially_destructible_v<T>;

} // namespace pmr

namespace detail {

// A Tree whose children are `Container` checks only its Payload (`tree.hpp`).
template <class Element, class Container>
inline constexpr bool releasable_element = pmr::releasable<Element>;

} // namespace detail

template <class T, std::size_t Alignment>
struct allocator_traits<aligned_allocator<T, Alignment>>
    : detail::allocator::aligned_allocator_traits<aligned_allocator<T, Alignment>> {};

template <class T, std::size_t Alignment>
struct allocator_traits<pmr::aligned_allocator<T, Alignment>>
    : detail::allocator::aligned_allocator_traits<pmr::aligned_allocator<T, Alignment>> {};

} // namespace bq
