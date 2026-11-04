#include <bq/allocator.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#include <malloc.h>
#endif

#if defined(__SANITIZE_ADDRESS__)
#define BQ_TEST_ADDRESS_SANITIZER
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define BQ_TEST_ADDRESS_SANITIZER
#endif
#endif

namespace {

struct operator_new_calls {
    std::size_t plain_new = 0;
    std::size_t aligned_new = 0;
    std::size_t plain_delete = 0;
    std::size_t aligned_delete = 0;
    std::size_t last_alignment = 0;

    friend bool operator==(operator_new_calls const&, operator_new_calls const&) = default;
};

thread_local operator_new_calls global_new_calls;

void* allocate_plain(std::size_t bytes) noexcept {
    return std::malloc(bytes == 0 ? 1 : bytes);
}

void* allocate_aligned(std::size_t bytes, std::align_val_t alignment) noexcept {
    auto const value = static_cast<std::size_t>(alignment);
    global_new_calls.last_alignment = value;
    std::size_t const rounded = (bytes + value - 1) / value * value;
#ifdef _MSC_VER
    return _aligned_malloc(rounded == 0 ? value : rounded, value);
#else
    return std::aligned_alloc(value, rounded == 0 ? value : rounded);
#endif
}

#ifdef __GNUC__
#define BQ_TEST_NOINLINE [[gnu::noinline]]
#else
#define BQ_TEST_NOINLINE
#endif

BQ_TEST_NOINLINE void release_plain(void* p) noexcept {
    std::free(p);
}

BQ_TEST_NOINLINE void release_aligned(void* p) noexcept {
#ifdef _MSC_VER
    _aligned_free(p);
#else
    std::free(p);
#endif
}

} // namespace

void* operator new(std::size_t bytes) {
    ++global_new_calls.plain_new;
    if (void* p = allocate_plain(bytes)) {
        return p;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t bytes, std::nothrow_t const&) noexcept {
    ++global_new_calls.plain_new;
    return allocate_plain(bytes);
}

void* operator new(std::size_t bytes, std::align_val_t alignment) {
    ++global_new_calls.aligned_new;
    if (void* p = allocate_aligned(bytes, alignment)) {
        return p;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t bytes, std::align_val_t alignment, std::nothrow_t const&) noexcept {
    ++global_new_calls.aligned_new;
    return allocate_aligned(bytes, alignment);
}

void operator delete(void* p) noexcept {
    ++global_new_calls.plain_delete;
    release_plain(p);
}

void operator delete(void* p, std::size_t) noexcept {
    ::operator delete(p);
}

void operator delete(void* p, std::nothrow_t const&) noexcept {
    ::operator delete(p);
}

void operator delete(void* p, std::align_val_t) noexcept {
    ++global_new_calls.aligned_delete;
    release_aligned(p);
}

void operator delete(void* p, std::size_t, std::align_val_t alignment) noexcept {
    ::operator delete(p, alignment);
}

void operator delete(void* p, std::align_val_t alignment, std::nothrow_t const&) noexcept {
    ::operator delete(p, alignment);
}

namespace {

using bq::test::aligned_to;
using bq::test::block_alignment;
using bq::test::block_call;
using bq::test::counting_resource;
using bq::test::default_resource_scope;
using bq::test::resource_call;

#ifdef BQ_TEST_ADDRESS_SANITIZER
constexpr bool address_sanitized = true;
#else
constexpr bool address_sanitized = false;
#endif

bool contains(std::vector<resource_call> const& calls, resource_call call) {
    return std::ranges::find(calls, call) != calls.end();
}

class keyed_resource : public std::pmr::memory_resource {
public:
    explicit keyed_resource(int key) : key_(key) {}

private:
    int key_;

    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        auto const* keyed = dynamic_cast<keyed_resource const*>(&other);
        return keyed != nullptr && keyed->key_ == key_;
    }
};

struct tracked_element {
    static inline int live = 0;
    std::string text;

    explicit tracked_element(std::string value) : text(std::move(value)) { ++live; }
    tracked_element(tracked_element const& other) : text(other.text) { ++live; }
    tracked_element(tracked_element&& other) noexcept : text(std::move(other.text)) { ++live; }
    tracked_element& operator=(tracked_element const&) = default;
    tracked_element& operator=(tracked_element&&) = default;
    ~tracked_element() { --live; }
};

template <class Allocator>
void check_element_lifetimes(Allocator const& allocator) {
    std::string const text(100, 'x');
    {
        std::vector<tracked_element, Allocator> vector(allocator);
        for (int i = 0; i < 10; ++i) {
            vector.emplace_back(text);
        }
        std::list<tracked_element, Allocator> list(vector.begin(), vector.end(), allocator);
        BOOST_TEST(tracked_element::live == 20);
        vector.erase(vector.begin());
        list.pop_back();
        BOOST_TEST(tracked_element::live == 18);
    }
    BOOST_TEST(tracked_element::live == 0);
}

struct alignas(128) over_aligned {
    char bytes[128];
};

template <template <class, std::size_t> class Family, class T, std::size_t Alignment>
concept specializable = requires { typename Family<T, Alignment>; };

template <class A, class B>
concept comparable = requires(A const& a, B const& b) { a == b; };

template <class Allocator, class U>
concept rebindable = requires { typename Allocator::template rebind<U>::other; };

template <class T>
struct ticket_pointer {
    using element_type = T;

    T* address = nullptr;
    std::size_t ticket = 0;

    T& operator*() const noexcept { return *address; }
    T* operator->() const noexcept { return address; }

    explicit operator bool() const noexcept { return address != nullptr; }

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

    std::pair<void*, std::size_t> allocate(std::size_t bytes) {
        void* address = ::operator new(bytes, std::align_val_t{32});
        outstanding.emplace(++allocations, record{address, bytes});
        return {address, allocations};
    }

    void deallocate(void* address, std::size_t ticket, std::size_t bytes) noexcept {
        auto found = outstanding.find(ticket);
        BOOST_TEST_REQUIRE((found != outstanding.end()));
        BOOST_TEST(found->second.address == address);
        BOOST_TEST(found->second.bytes == bytes);
        ::operator delete(address, std::align_val_t{32});
        outstanding.erase(found);
    }
};

template <class T>
class ticket_allocator {
public:
    using value_type = T;
    using pointer = ticket_pointer<T>;

    template <class U>
    struct rebind {
        using other = ticket_allocator<U>;
    };

    explicit ticket_allocator(ticket_arena& arena) noexcept : arena_(&arena) {}

    template <class U>
    ticket_allocator(ticket_allocator<U> const& other) noexcept : arena_(other.arena()) {}

    ticket_arena* arena() const noexcept { return arena_; }

    pointer allocate(std::size_t n) {
        auto [address, ticket] = arena_->allocate(n * sizeof(T));
        return {static_cast<T*>(address), ticket};
    }

    void deallocate(pointer p, std::size_t n) noexcept {
        arena_->deallocate(p.address, p.ticket, n * sizeof(T));
    }

    template <class U>
    friend bool operator==(ticket_allocator const& a, ticket_allocator<U> const& b) noexcept {
        return a.arena() == b.arena();
    }

private:
    ticket_arena* arena_;
};

enum class type_agnostic_traits_form {
    well_formed,
    no_alignment,
    not_power_of_two,
    under_element_alignment,
    runtime_alignment,
    no_pointer_conversion,
    throwing_pointer_conversion,
    no_standard_traits,
    byte_not_type_agnostic,
    byte_alignment_differs,
    no_rebind_conversion
};

template <class T, type_agnostic_traits_form Kind>
struct probe_allocator : std::allocator<T> {
    template <class U>
    struct rebind {
        using other = probe_allocator<U, Kind>;
    };

    probe_allocator() = default;

    template <class U>
        requires(Kind != type_agnostic_traits_form::no_rebind_conversion)
    probe_allocator(probe_allocator<U, Kind> const&) noexcept {}
};

template <class T>
struct raw_pointer_conversion {
    template <class U>
    static U* rebind_pointer(T* p) noexcept {
        return static_cast<U*>(static_cast<void*>(p));
    }
};

template <class T, type_agnostic_traits_form Kind, std::size_t Alignment = 64>
struct probe_traits : std::allocator_traits<probe_allocator<T, Kind>>, raw_pointer_conversion<T> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = Alignment;
};

template <class T>
struct one_way_allocator : std::allocator<T> {
    template <class U>
    struct rebind {
        using other =
            std::conditional_t<std::is_same_v<U, std::byte>,
                               probe_allocator<std::byte, type_agnostic_traits_form::well_formed>,
                               one_way_allocator<U>>;
    };

    one_way_allocator() = default;

    template <class U>
    one_way_allocator(one_way_allocator<U> const&) noexcept {}
};

template <class T, std::size_t Alignment = 64>
using stateless_aligned = bq::aligned_allocator<T, Alignment>;

template <class T, std::size_t Alignment = 64>
using pmr_aligned = bq::pmr::aligned_allocator<T, Alignment>;

bool all_sized_aligned(std::vector<resource_call> const& calls, std::size_t alignment = 64) {
    return !calls.empty() && std::ranges::all_of(calls, [alignment](resource_call const& call) {
        return call.alignment == block_alignment(call.bytes, alignment);
    });
}

class new_calls_scope {
public:
    new_calls_scope() noexcept : before_(global_new_calls) {}

    operator_new_calls calls() const noexcept {
        return {global_new_calls.plain_new - before_.plain_new,
                global_new_calls.aligned_new - before_.aligned_new,
                global_new_calls.plain_delete - before_.plain_delete,
                global_new_calls.aligned_delete - before_.aligned_delete,
                global_new_calls.last_alignment};
    }

private:
    operator_new_calls before_;
};

template <class T, std::size_t Alignment>
operator_new_calls new_calls_for(std::size_t n) {
    bq::aligned_allocator<T, Alignment> allocator;
    new_calls_scope scope;
    global_new_calls.last_alignment = 0;
    T* p = allocator.allocate(n);
    auto const after_allocate = scope.calls();
    BOOST_TEST(aligned_to(p, block_alignment(n * sizeof(T), Alignment)));
    allocator.deallocate(p, n);
    auto calls = scope.calls();
    calls.last_alignment = after_allocate.last_alignment;
    return calls;
}

operator_new_calls plain_calls() {
    return {.plain_new = 1, .plain_delete = 1};
}

operator_new_calls aligned_calls(std::size_t alignment) {
    return {.aligned_new = 1, .aligned_delete = 1, .last_alignment = alignment};
}

operator_new_calls expected_calls(std::size_t alignment) {
    return alignment <= __STDCPP_DEFAULT_NEW_ALIGNMENT__ ? plain_calls() : aligned_calls(alignment);
}

struct alignas(32) wide_lane {
    std::byte bytes[32];
};

} // namespace

template <class T>
struct bq::allocator_traits<ticket_allocator<T>> : std::allocator_traits<ticket_allocator<T>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 32;

    template <class U>
    static ticket_pointer<U> rebind_pointer(ticket_pointer<T> p) noexcept {
        return {static_cast<U*>(static_cast<void*>(p.address)), p.ticket};
    }
};

template <class T, type_agnostic_traits_form Kind>
struct bq::allocator_traits<probe_allocator<T, Kind>> : probe_traits<T, Kind> {};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::no_alignment>>
    : std::allocator_traits<probe_allocator<T, type_agnostic_traits_form::no_alignment>>,
      raw_pointer_conversion<T> {
    static constexpr bool is_type_agnostic = true;
};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::not_power_of_two>>
    : probe_traits<T, type_agnostic_traits_form::not_power_of_two, 48> {};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::under_element_alignment>>
    : probe_traits<T, type_agnostic_traits_form::under_element_alignment, 1> {};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::runtime_alignment>>
    : probe_traits<T, type_agnostic_traits_form::runtime_alignment> {
    static inline std::size_t alignment = 64;
};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::no_pointer_conversion>>
    : std::allocator_traits<probe_allocator<T, type_agnostic_traits_form::no_pointer_conversion>> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 64;
};

template <class T>
struct bq::allocator_traits<
    probe_allocator<T, type_agnostic_traits_form::throwing_pointer_conversion>>
    : probe_traits<T, type_agnostic_traits_form::throwing_pointer_conversion> {
    template <class U>
    static U* rebind_pointer(T* p) {
        return static_cast<U*>(static_cast<void*>(p));
    }
};

template <class T>
struct bq::allocator_traits<probe_allocator<T, type_agnostic_traits_form::no_standard_traits>>
    : raw_pointer_conversion<T> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 64;
};

template <>
struct bq::allocator_traits<
    probe_allocator<std::byte, type_agnostic_traits_form::byte_not_type_agnostic>>
    : std::allocator_traits<
          probe_allocator<std::byte, type_agnostic_traits_form::byte_not_type_agnostic>> {
    static constexpr bool is_type_agnostic = false;
};

template <>
struct bq::allocator_traits<
    probe_allocator<std::byte, type_agnostic_traits_form::byte_alignment_differs>>
    : probe_traits<std::byte, type_agnostic_traits_form::byte_alignment_differs, 32> {};

template <class T>
struct bq::allocator_traits<one_way_allocator<T>> : std::allocator_traits<one_way_allocator<T>>,
                                                    raw_pointer_conversion<T> {
    static constexpr bool is_type_agnostic = true;
    static constexpr std::size_t alignment = 64;
};

BOOST_AUTO_TEST_SUITE(aligned_allocator)

BOOST_AUTO_TEST_CASE(allocates_large_blocks_at_default_alignment_of_64) {
    bq::aligned_allocator<char> allocator;
    using traits = std::allocator_traits<decltype(allocator)>;
    for (int round = 0; round < 8; ++round) {
        char* p = traits::allocate(allocator, 64 + round);
        BOOST_TEST(aligned_to(p, 64));
        traits::deallocate(allocator, p, 64 + round);
    }
}

BOOST_AUTO_TEST_CASE(aligns_each_block_to_its_size_up_to_the_alignment) {
    for (std::size_t bytes :
         {1u, 2u, 7u, 8u, 15u, 16u, 17u, 19u, 31u, 32u, 33u, 63u, 64u, 65u, 127u, 128u, 1000u}) {
        std::size_t const alignment = block_alignment(bytes);
        BOOST_TEST_CONTEXT("bytes " << bytes) {
            BOOST_TEST((new_calls_for<char, 64>(bytes) == expected_calls(alignment)));
        }
    }
    BOOST_TEST((new_calls_for<char, 64>(16) == plain_calls()));
    BOOST_TEST((new_calls_for<char, 64>(32) == aligned_calls(32)));
    BOOST_TEST((new_calls_for<char, 64>(63) == aligned_calls(32)));
    BOOST_TEST((new_calls_for<char, 64>(64) == aligned_calls(64)));
    BOOST_TEST((new_calls_for<char, 64>(4096) == aligned_calls(64)));
    BOOST_TEST((new_calls_for<std::uint32_t, 64>(5) == plain_calls()));
    BOOST_TEST((new_calls_for<std::uint32_t, 64>(10) == aligned_calls(32)));
    BOOST_TEST((new_calls_for<char, 128>(200) == aligned_calls(128)));
    BOOST_TEST((new_calls_for<char, 32>(200) == aligned_calls(32)));
}

BOOST_AUTO_TEST_CASE(zero_count_keeps_the_full_alignment_for_every_element_type) {
    BOOST_TEST((new_calls_for<int, 64>(0) == aligned_calls(64)));
    BOOST_TEST((new_calls_for<char, 64>(0) == aligned_calls(64)));
    BOOST_TEST((new_calls_for<wide_lane, 64>(0) == aligned_calls(64)));
    BOOST_TEST((new_calls_for<char, 128>(0) == aligned_calls(128)));
    BOOST_TEST((new_calls_for<wide_lane, 64>(1) == aligned_calls(32)));
    BOOST_TEST((new_calls_for<wide_lane, 64>(2) == aligned_calls(64)));
}

BOOST_AUTO_TEST_CASE(rebound_allocators_release_blocks_in_the_allocated_form) {
    bq::aligned_allocator<char> bytes;
    bq::aligned_allocator<std::uint64_t> words(bytes);
    using byte_traits = bq::allocator_traits<bq::aligned_allocator<char>>;
    for (std::size_t count : {0u, 2u, 3u, 4u, 8u, 9u}) {
        new_calls_scope scope;
        char* p = bytes.allocate(count * 8);
        words.deallocate(byte_traits::rebind_pointer<std::uint64_t>(p), count);
        auto const calls = scope.calls();
        BOOST_TEST_CONTEXT("words " << count) {
            BOOST_TEST(calls.plain_new == calls.plain_delete);
            BOOST_TEST(calls.aligned_new == calls.aligned_delete);
            BOOST_TEST(calls.plain_new + calls.aligned_new == 1u);
        }
    }
}

BOOST_AUTO_TEST_CASE(zero_count_forwards_to_operator_new) {
    bq::aligned_allocator<int> allocator;
    int* p = allocator.allocate(0);
    BOOST_TEST(p != nullptr);
    BOOST_TEST(aligned_to(p, 64));
    allocator.deallocate(p, 0);
}

BOOST_AUTO_TEST_CASE(count_beyond_max_size_throws_bad_array_new_length) {
    bq::aligned_allocator<std::uint32_t> allocator;
    std::size_t const max = std::numeric_limits<std::size_t>::max() / 4;
    BOOST_TEST(allocator.max_size() == max);
    BOOST_CHECK_THROW(allocator.allocate(max + 1), std::bad_array_new_length);
}

BOOST_AUTO_TEST_CASE(serves_standard_containers_of_nontrivial_elements) {
    std::string const text(100, 'x');
    std::list<std::string, bq::aligned_allocator<std::string>> list{text, text};
    std::vector<std::string, bq::aligned_allocator<std::string>> vector(list.begin(), list.end());
    vector.emplace_back(text);
    auto copy = vector;
    BOOST_TEST(copy.size() == 3u);
    BOOST_TEST(copy.back() == text);
    BOOST_TEST(aligned_to(vector.data(), 64));

    auto moved = std::move(copy);
    copy = std::move(moved);
    swap(copy, vector);
    BOOST_TEST(copy.size() == 3u);
    BOOST_TEST(vector.size() == 3u);
}

BOOST_AUTO_TEST_CASE(containers_construct_and_destroy_every_element) {
    check_element_lifetimes(stateless_aligned<tracked_element>());
}

BOOST_AUTO_TEST_CASE(allocation_failure_throws_bad_alloc,
                     *boost::unit_test::enable_if<!address_sanitized>()) {
    stateless_aligned<char> allocator;
    BOOST_CHECK_THROW(allocator.allocate(allocator.max_size() / 2), std::bad_alloc);
    allocator.deallocate(allocator.allocate(1), 1);
}

BOOST_AUTO_TEST_CASE(stateless_instances_are_empty_and_interchangeable_across_element_types) {
    using traits = std::allocator_traits<stateless_aligned<int>>;
    static_assert(std::is_empty_v<stateless_aligned<int>>);
    static_assert(traits::is_always_equal::value);
    static_assert(!traits::propagate_on_container_copy_assignment::value);
    static_assert(traits::propagate_on_container_move_assignment::value);
    static_assert(!traits::propagate_on_container_swap::value);
    static_assert(std::is_nothrow_default_constructible_v<stateless_aligned<int>>);
    static_assert(
        std::is_nothrow_constructible_v<stateless_aligned<int>, stateless_aligned<double> const&>);
    static_assert(std::is_same_v<traits::rebind_alloc<double>, stateless_aligned<double>>);
    static_assert(
        std::is_same_v<std::allocator_traits<stateless_aligned<int, 128>>::rebind_alloc<char>,
                       stateless_aligned<char, 128>>);
    static_assert(!std::is_convertible_v<stateless_aligned<int, 128>, stateless_aligned<int>>);
    static_assert(!std::is_constructible_v<stateless_aligned<int>, stateless_aligned<int, 128>>);
    static_assert(noexcept(stateless_aligned<int>() == stateless_aligned<double>()));
    static_assert(!comparable<stateless_aligned<int>, stateless_aligned<int, 128>>);

    stateless_aligned<int> a;
    stateless_aligned<double> b(a);
    BOOST_TEST((a == b));
    BOOST_TEST(!(a != b));
    BOOST_TEST((traits::select_on_container_copy_construction(a) == a));
}

BOOST_AUTO_TEST_CASE(explicit_stronger_alignment_serves_over_aligned_elements) {
    stateless_aligned<over_aligned, 128> allocator;
    over_aligned* p = allocator.allocate(2);
    BOOST_TEST(aligned_to(p, 128));
    allocator.deallocate(p, 2);

    stateless_aligned<char, 4096> page;
    char* q = page.allocate(4096);
    BOOST_TEST(aligned_to(q, 4096));
    page.deallocate(q, 4096);
}

BOOST_AUTO_TEST_CASE(incompatible_alignment_is_rejected_at_compile_time) {
    static_assert(specializable<bq::aligned_allocator, over_aligned, 128>);
    static_assert(!specializable<bq::aligned_allocator, over_aligned, 64>);
    static_assert(!specializable<bq::aligned_allocator, std::uint32_t, 2>);
    static_assert(!specializable<bq::aligned_allocator, char, 0>);
    static_assert(!specializable<bq::aligned_allocator, char, 48>);
    static_assert(rebindable<stateless_aligned<char>, std::uint64_t>);
    static_assert(!rebindable<stateless_aligned<char>, over_aligned>);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(pmr_aligned_allocator)

BOOST_AUTO_TEST_CASE(forwards_exact_byte_extent_and_alignment_to_resource) {
    counting_resource resource;
    pmr_aligned<std::uint32_t> allocator(&resource);
    std::uint32_t* p = allocator.allocate(5);
    allocator.deallocate(p, 5);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{{20, 16}}));
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{{20, 16}}));
}

BOOST_AUTO_TEST_CASE(passes_the_size_dependent_alignment_to_resource) {
    counting_resource resource;
    pmr_aligned<char> bytes(&resource);
    std::vector<resource_call> expected;
    for (std::size_t n : {1u, 15u, 16u, 17u, 31u, 32u, 63u, 64u, 65u, 1000u}) {
        bytes.deallocate(bytes.allocate(n), n);
        expected.push_back(block_call(n));
    }
    pmr_aligned<char, 128> wide(&resource);
    wide.deallocate(wide.allocate(200), 200);
    expected.push_back({200, 128});
    pmr_aligned<wide_lane> lanes(&resource);
    lanes.deallocate(lanes.allocate(0), 0);
    expected.push_back({0, 64});
    BOOST_TEST((resource.allocations == expected));
    BOOST_TEST((resource.deallocations == expected));
    BOOST_TEST((expected[2] == resource_call{16, 16}));
    BOOST_TEST((expected[5] == resource_call{32, 32}));
    BOOST_TEST((expected[6] == resource_call{63, 32}));
    BOOST_TEST((expected[7] == resource_call{64, 64}));
}

BOOST_AUTO_TEST_CASE(zero_count_forwards_to_resource_across_types) {
    counting_resource resource;
    pmr_aligned<std::uint64_t> wide(&resource);
    pmr_aligned<std::uint16_t> narrow(wide);
    std::uint64_t* p = wide.allocate(0);
    using traits = bq::allocator_traits<pmr_aligned<std::uint64_t>>;
    narrow.deallocate(traits::rebind_pointer<std::uint16_t>(p), 0);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{{0, 64}}));
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{{0, 64}}));
}

BOOST_AUTO_TEST_CASE(overflowing_count_bypasses_resource) {
    counting_resource resource;
    pmr_aligned<std::uint64_t> allocator(&resource);
    BOOST_TEST(allocator.max_size() == std::numeric_limits<std::size_t>::max() / 8);
    BOOST_CHECK_THROW(allocator.allocate(allocator.max_size() + 1), std::bad_array_new_length);
    BOOST_TEST(resource.allocations.empty());
    BOOST_TEST(resource.deallocations.empty());
}

BOOST_AUTO_TEST_CASE(resource_failure_propagates_without_changing_allocator) {
    pmr_aligned<int> allocator(std::pmr::null_memory_resource());
    BOOST_CHECK_THROW(allocator.allocate(1), std::bad_alloc);
    BOOST_TEST(allocator.resource() == std::pmr::null_memory_resource());
}

BOOST_AUTO_TEST_CASE(containers_construct_and_destroy_every_element) {
    counting_resource resource;
    check_element_lifetimes(pmr_aligned<tracked_element>(&resource));
    BOOST_TEST(resource.live() == 0u);
}

BOOST_AUTO_TEST_CASE(default_construction_and_copy_selection_use_then_current_default_resource) {
    counting_resource first;
    counting_resource second;
    static_assert(std::is_nothrow_default_constructible_v<pmr_aligned<int>>);

    std::optional<pmr_aligned<int>> allocator;
    {
        default_resource_scope scope(&first);
        allocator.emplace();
    }
    BOOST_TEST(allocator->resource() == &first);

    default_resource_scope scope(&second);
    BOOST_TEST(allocator->resource() == &first);
    auto selected =
        std::allocator_traits<pmr_aligned<int>>::select_on_container_copy_construction(*allocator);
    BOOST_TEST(selected.resource() == &second);
}

BOOST_AUTO_TEST_CASE(equality_follows_resource_equality_across_element_types) {
    keyed_resource one(1);
    keyed_resource also_one(1);
    keyed_resource two(2);
    pmr_aligned<int> a(&one);
    pmr_aligned<double> same(&one);
    pmr_aligned<char> equal_resource(&also_one);
    pmr_aligned<int> other(&two);

    static_assert(noexcept(a == same));
    BOOST_TEST((a == same));
    BOOST_TEST((a == equal_resource));
    BOOST_TEST((a != other));

    pmr_aligned<long long> from_equal(equal_resource);
    long long* q = from_equal.allocate(3);
    pmr_aligned<long long>(a).deallocate(q, 3);
}

BOOST_AUTO_TEST_CASE(rebound_construction_preserves_resource_and_alignment) {
    counting_resource resource;
    pmr_aligned<char, 256> source(&resource);
    pmr_aligned<double, 256> rebound(source);
    static_assert(
        std::is_nothrow_constructible_v<pmr_aligned<double, 256>, pmr_aligned<char, 256> const&>);
    static_assert(std::is_convertible_v<pmr_aligned<char, 256>, pmr_aligned<double, 256>>);
    static_assert(
        std::is_same_v<std::allocator_traits<pmr_aligned<char, 256>>::rebind_alloc<double>,
                       pmr_aligned<double, 256>>);
    BOOST_TEST(rebound.resource() == &resource);
    rebound.deallocate(rebound.allocate(32), 32);
    BOOST_TEST((resource.allocations == std::vector<resource_call>{{256, 256}}));
}

BOOST_AUTO_TEST_CASE(containers_never_propagate_it_and_alignments_never_mix) {
    using traits = std::allocator_traits<pmr_aligned<int>>;
    static_assert(!traits::is_always_equal::value);
    static_assert(!traits::propagate_on_container_copy_assignment::value);
    static_assert(!traits::propagate_on_container_move_assignment::value);
    static_assert(!traits::propagate_on_container_swap::value);
    static_assert(std::is_nothrow_copy_constructible_v<pmr_aligned<int>>);
    static_assert(std::is_nothrow_move_constructible_v<pmr_aligned<int>>);
    static_assert(std::is_nothrow_copy_assignable_v<pmr_aligned<int>>);
    static_assert(std::is_nothrow_move_assignable_v<pmr_aligned<int>>);
    static_assert(!std::is_constructible_v<pmr_aligned<int>, pmr_aligned<int, 128>>);
    static_assert(!std::is_constructible_v<pmr_aligned<int, 128>, pmr_aligned<int>>);
    static_assert(std::is_nothrow_constructible_v<pmr_aligned<int>, std::pmr::memory_resource*>);
    static_assert(!std::is_convertible_v<std::pmr::memory_resource*, pmr_aligned<int>>);
    static_assert(!std::is_constructible_v<pmr_aligned<int>, stateless_aligned<int>>);
    static_assert(!comparable<pmr_aligned<int>, pmr_aligned<int, 128>>);
}

BOOST_AUTO_TEST_CASE(uses_allocator_construction_accepts_standard_pmr_allocator) {
    counting_resource resource;
    using client = std::vector<std::uint32_t, pmr_aligned<std::uint32_t>>;
    std::pmr::polymorphic_allocator<char> standard(&resource);
    static_assert(std::is_nothrow_convertible_v<std::pmr::polymorphic_allocator<char>,
                                                pmr_aligned<std::uint32_t>>);
    static_assert(
        !std::is_convertible_v<pmr_aligned<std::uint32_t>, std::pmr::polymorphic_allocator<char>>);

    auto values = std::make_obj_using_allocator<client>(standard, 3u, 7u);
    BOOST_TEST(values.get_allocator().resource() == &resource);
    BOOST_TEST((values == client{7u, 7u, 7u}));
    BOOST_TEST(contains(resource.allocations, {12, 8}));
    BOOST_TEST(all_sized_aligned(resource.allocations));
}

BOOST_AUTO_TEST_CASE(standard_containers_follow_nonpropagating_allocator_rules) {
    using strings = std::list<std::string, pmr_aligned<std::string>>;
    std::string const text(100, 'x');
    counting_resource source_resource;
    counting_resource target_resource;
    counting_resource default_resource;
    default_resource_scope scope(&default_resource);

    strings source({text, text}, pmr_aligned<std::string>(&source_resource));
    BOOST_TEST(all_sized_aligned(source_resource.allocations));

    strings copy(source);
    BOOST_TEST(copy.get_allocator().resource() == &default_resource);

    strings extended(source, pmr_aligned<std::string>(&target_resource));
    BOOST_TEST(extended.get_allocator().resource() == &target_resource);

    strings assigned{pmr_aligned<std::string>(&target_resource)};
    assigned = source;
    BOOST_TEST(assigned.get_allocator().resource() == &target_resource);
    assigned = std::move(copy);
    BOOST_TEST(assigned.get_allocator().resource() == &target_resource);
    BOOST_TEST((assigned == strings{text, text}));

    strings moved(std::move(source));
    BOOST_TEST(moved.get_allocator().resource() == &source_resource);
    BOOST_TEST(moved.back() == text);

    strings peer({text}, pmr_aligned<std::string>(&source_resource));
    swap(moved, peer);
    BOOST_TEST(moved.size() == 1u);
    BOOST_TEST(peer.get_allocator().resource() == &source_resource);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(type_agnostic_allocator)

BOOST_AUTO_TEST_CASE(supplied_families_declare_raw_pointer_member_types) {
    static_assert(std::is_same_v<stateless_aligned<int>::pointer, int*>);
    static_assert(std::is_same_v<stateless_aligned<int>::const_pointer, int const*>);
    static_assert(std::is_same_v<stateless_aligned<int>::size_type, std::size_t>);
    static_assert(std::is_same_v<stateless_aligned<int>::difference_type, std::ptrdiff_t>);
    static_assert(std::is_same_v<pmr_aligned<int>::pointer, int*>);
    static_assert(std::is_same_v<pmr_aligned<int>::const_pointer, int const*>);
    static_assert(std::is_same_v<pmr_aligned<int>::size_type, std::size_t>);
    static_assert(std::is_same_v<pmr_aligned<int>::difference_type, std::ptrdiff_t>);
}

BOOST_AUTO_TEST_CASE(supplied_families_are_type_agnostic_and_standard_allocators_are_not) {
    static_assert(bq::type_agnostic_allocator<stateless_aligned<int>>);
    static_assert(bq::type_agnostic_allocator<stateless_aligned<over_aligned, 128>>);
    static_assert(bq::type_agnostic_allocator<pmr_aligned<std::string>>);
    static_assert(bq::allocator_traits<pmr_aligned<char, 256>>::alignment == 256);
    static_assert(bq::allocator_traits<stateless_aligned<char>>::alignment == 64);

    static_assert(!bq::type_agnostic_allocator<std::allocator<int>>);
    static_assert(!bq::type_agnostic_allocator<std::pmr::polymorphic_allocator<int>>);
    static_assert(!bq::allocator_traits<std::allocator<int>>::is_type_agnostic);
    static_assert(!bq::allocator_traits<std::pmr::polymorphic_allocator<int>>::is_type_agnostic);
}

BOOST_AUTO_TEST_CASE(unified_traits_retain_the_standard_interface) {
    static_assert(std::is_base_of_v<std::allocator_traits<std::allocator<int>>,
                                    bq::allocator_traits<std::allocator<int>>>);
    static_assert(std::is_base_of_v<std::allocator_traits<stateless_aligned<int>>,
                                    bq::allocator_traits<stateless_aligned<int>>>);
    static_assert(std::is_base_of_v<std::allocator_traits<pmr_aligned<int>>,
                                    bq::allocator_traits<pmr_aligned<int>>>);
    static_assert(std::is_same_v<bq::allocator_traits<pmr_aligned<int>>::rebind_alloc<char>,
                                 pmr_aligned<char>>);
    static_assert(
        std::is_same_v<bq::allocator_traits<pmr_aligned<int>>::propagate_on_container_swap,
                       std::false_type>);

    counting_resource resource;
    pmr_aligned<std::string> allocator(&resource);
    using traits = bq::allocator_traits<pmr_aligned<std::string>>;
    std::string* p = traits::allocate(allocator, 1);
    traits::construct(allocator, p, "value");
    BOOST_TEST(*p == "value");
    traits::destroy(allocator, p);
    traits::deallocate(allocator, p, 1);
    BOOST_TEST(traits::select_on_container_copy_construction(allocator).resource() ==
               std::pmr::get_default_resource());
    BOOST_TEST(
        (resource.deallocations == std::vector<resource_call>{block_call(sizeof(std::string))}));
}

BOOST_AUTO_TEST_CASE(conforming_third_party_fancy_pointer_family_is_accepted) {
    static_assert(bq::type_agnostic_allocator<ticket_allocator<std::uint64_t>>);
    static_assert(bq::type_agnostic_allocator<
                  probe_allocator<std::uint32_t, type_agnostic_traits_form::well_formed>>);
}

BOOST_AUTO_TEST_CASE(malformed_type_agnostic_traits_are_rejected) {
    using enum type_agnostic_traits_form;
    static_assert(!bq::type_agnostic_allocator<probe_allocator<std::uint32_t, no_alignment>>);
    static_assert(!bq::type_agnostic_allocator<probe_allocator<std::uint32_t, not_power_of_two>>);
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, under_element_alignment>>);
    static_assert(bq::type_agnostic_allocator<probe_allocator<char, under_element_alignment>>);
    static_assert(!bq::type_agnostic_allocator<probe_allocator<std::uint32_t, runtime_alignment>>);
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, no_pointer_conversion>>);
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, throwing_pointer_conversion>>);
    static_assert(!bq::type_agnostic_allocator<probe_allocator<std::uint32_t, no_standard_traits>>);
}

BOOST_AUTO_TEST_CASE(byte_rebind_outside_the_family_is_rejected) {
    using enum type_agnostic_traits_form;
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, byte_not_type_agnostic>>);
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, byte_alignment_differs>>);
    static_assert(
        !bq::type_agnostic_allocator<probe_allocator<std::uint32_t, no_rebind_conversion>>);
    static_assert(bq::detail::allocator::type_agnostic_instance<
                  probe_allocator<std::uint32_t, no_rebind_conversion>>);
    static_assert(!bq::type_agnostic_allocator<one_way_allocator<std::uint32_t>>);
    static_assert(bq::type_agnostic_allocator<probe_allocator<std::byte, well_formed>>);
}

BOOST_AUTO_TEST_CASE(pointer_conversion_preserves_null_and_round_trips) {
    using traits = bq::allocator_traits<pmr_aligned<std::uint16_t>>;
    static_assert(noexcept(traits::rebind_pointer<std::uint32_t>(nullptr)));
    BOOST_TEST(traits::rebind_pointer<std::uint32_t>(nullptr) == nullptr);

    counting_resource resource;
    pmr_aligned<std::uint16_t> allocator(&resource);
    std::uint16_t* p = allocator.allocate(4);
    BOOST_TEST(traits::rebind_pointer<std::uint16_t>(p) == p);
    std::uint32_t* wide = traits::rebind_pointer<std::uint32_t>(p);
    BOOST_TEST(
        bq::allocator_traits<pmr_aligned<std::uint32_t>>::rebind_pointer<std::uint16_t>(wide) == p);
    BOOST_TEST(resource.allocations.size() == 1u);
    BOOST_TEST(resource.deallocations.empty());
    allocator.deallocate(p, 4);
}

BOOST_AUTO_TEST_CASE(rebound_pmr_allocators_release_each_others_allocations_by_byte_extent) {
    counting_resource resource;
    pmr_aligned<std::uint16_t> narrow(&resource);
    pmr_aligned<std::uint64_t> wide(narrow);
    using narrow_traits = bq::allocator_traits<pmr_aligned<std::uint16_t>>;
    using wide_traits = bq::allocator_traits<pmr_aligned<std::uint64_t>>;

    std::uint16_t* original = narrow.allocate(8);
    wide.deallocate(narrow_traits::rebind_pointer<std::uint64_t>(original), 2);

    std::uint64_t* replacement = wide.allocate(3);
    narrow.deallocate(wide_traits::rebind_pointer<std::uint16_t>(replacement), 12);

    BOOST_TEST((resource.allocations == std::vector<resource_call>{{16, 16}, {24, 16}}));
    BOOST_TEST((resource.deallocations == std::vector<resource_call>{{16, 16}, {24, 16}}));
}

BOOST_AUTO_TEST_CASE(rebound_stateless_allocators_release_each_others_allocations) {
    stateless_aligned<char, 128> bytes;
    stateless_aligned<over_aligned, 128> blocks(bytes);
    using byte_traits = bq::allocator_traits<stateless_aligned<char, 128>>;
    using block_traits = bq::allocator_traits<stateless_aligned<over_aligned, 128>>;
    BOOST_TEST(byte_traits::rebind_pointer<over_aligned>(nullptr) == nullptr);

    char* original = bytes.allocate(256);
    blocks.deallocate(byte_traits::rebind_pointer<over_aligned>(original), 2);

    over_aligned* replacement = blocks.allocate(1);
    BOOST_TEST(aligned_to(replacement, 128));
    bytes.deallocate(block_traits::rebind_pointer<char>(replacement), 128);
}

BOOST_AUTO_TEST_CASE(fancy_pointer_conversion_carries_handle_state_beyond_address) {
    ticket_arena arena;
    ticket_allocator<std::uint64_t> wide(arena);
    ticket_allocator<std::uint16_t> narrow(wide);
    using wide_traits = bq::allocator_traits<ticket_allocator<std::uint64_t>>;
    using narrow_traits = bq::allocator_traits<ticket_allocator<std::uint16_t>>;

    auto original = wide.allocate(2);
    auto converted = wide_traits::rebind_pointer<std::uint16_t>(original);
    BOOST_TEST(converted.ticket == original.ticket);
    BOOST_TEST(arena.allocations == 1u);
    BOOST_TEST((wide_traits::rebind_pointer<std::uint64_t>(original) == original));
    BOOST_TEST((narrow_traits::rebind_pointer<std::uint64_t>(converted) == original));
    narrow.deallocate(converted, 8);

    auto replacement = narrow.allocate(4);
    wide.deallocate(narrow_traits::rebind_pointer<std::uint64_t>(replacement), 1);
    BOOST_TEST(arena.outstanding.empty());

    BOOST_TEST(!wide_traits::rebind_pointer<std::uint16_t>(ticket_pointer<std::uint64_t>{}));
}

BOOST_AUTO_TEST_SUITE_END()
