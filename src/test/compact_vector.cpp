#include <bq/compact_vector.hpp>

#include "support.hpp"

#include <boost/container/options.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <list>
#include <memory>
#include <memory_resource>
#include <random>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace {

struct allocation_log {
    struct call {
        std::size_t bytes;
        std::size_t alignment;
    };

    static inline std::vector<call> allocations;
    static inline std::vector<call> deallocations;

    static void reset() {
        allocations.clear();
        deallocations.clear();
    }

    static std::size_t live_bytes() {
        std::size_t bytes = 0;
        for (auto const& c : allocations) {
            bytes += c.bytes;
        }
        for (auto const& c : deallocations) {
            bytes -= c.bytes;
        }
        return bytes;
    }
};

template <class T>
struct counting_allocator {
    using value_type = T;

    counting_allocator() = default;

    template <class U>
    counting_allocator(counting_allocator<U> const&) noexcept {}

    T* allocate(std::size_t n) {
        allocation_log::allocations.push_back({n * sizeof(T), alignof(T)});
        return std::allocator<T>().allocate(n);
    }

    void deallocate(T* p, std::size_t n) noexcept {
        allocation_log::deallocations.push_back({n * sizeof(T), alignof(T)});
        std::allocator<T>().deallocate(p, n);
    }

    template <class U>
    friend bool operator==(counting_allocator, counting_allocator<U>) noexcept {
        return true;
    }
};

struct fragile {
    static inline int live = 0;
    static inline int copies = 0;
    static inline int moves = 0;
    static inline int copies_before_throw = -1;
    static inline int moves_before_throw = -1;

    int value;

    fragile() : value(-1) { ++live; }

    fragile(int v) : value(v) { ++live; }

    fragile(fragile const& other) : value(other.value) {
        count_copy();
        ++live;
    }

    fragile(fragile&& other) noexcept(false) : value(other.value) {
        count_move();
        ++live;
    }

    fragile& operator=(fragile const& other) {
        count_copy();
        value = other.value;
        return *this;
    }

    fragile& operator=(fragile&& other) noexcept(false) {
        count_move();
        value = other.value;
        return *this;
    }

    ~fragile() { --live; }

    static void count_copy() {
        if (copies_before_throw == 0) {
            throw std::runtime_error("copy failure");
        }
        --copies_before_throw;
        ++copies;
    }

    static void count_move() {
        if (moves_before_throw == 0) {
            throw std::runtime_error("move failure");
        }
        --moves_before_throw;
        ++moves;
    }

    static void reset() {
        copies = 0;
        moves = 0;
        copies_before_throw = -1;
        moves_before_throw = -1;
    }
};

template <class T>
struct small_allocator : std::allocator<T> {
    template <class U>
    struct rebind {
        using other = small_allocator<U>;
    };

    small_allocator() = default;

    template <class U>
    small_allocator(small_allocator<U> const&) noexcept {}

    std::size_t max_size() const noexcept { return 4; }
};

template <class T, bool Propagate>
struct tagged_allocator {
    using value_type = T;
    using propagate_on_container_copy_assignment = std::bool_constant<Propagate>;
    using propagate_on_container_move_assignment = std::bool_constant<Propagate>;
    using propagate_on_container_swap = std::bool_constant<Propagate>;
    using is_always_equal = std::false_type;

    template <class U>
    struct rebind {
        using other = tagged_allocator<U, Propagate>;
    };

    int id = 0;

    tagged_allocator() = default;

    explicit tagged_allocator(int id) noexcept : id(id) {}

    template <class U>
    tagged_allocator(tagged_allocator<U, Propagate> const& other) noexcept : id(other.id) {}

    tagged_allocator select_on_container_copy_construction() const noexcept {
        return tagged_allocator(id + 100);
    }

    T* allocate(std::size_t n) { return counting_allocator<T>().allocate(n); }

    void deallocate(T* p, std::size_t n) noexcept { counting_allocator<T>().deallocate(p, n); }

    friend bool operator==(tagged_allocator a, tagged_allocator b) noexcept { return a.id == b.id; }
};

template <class T>
using propagating_vector = bq::compact_vector<T, tagged_allocator<T, true>>;

template <class T>
using sticky_vector = bq::compact_vector<T, tagged_allocator<T, false>>;

template <class T>
using counted_vector = bq::compact_vector<T, counting_allocator<T>>;

struct less_only {
    int value;

    friend bool operator<(less_only a, less_only b) { return a.value < b.value; }
};

struct alignas(64) wide {
    int value;
    std::byte rest[64 - sizeof(int)]{};
};

struct recursive {
    int value;
    counted_vector<recursive> children;
};

template <class Vector>
std::vector<std::size_t> capacities_of_appends(int count) {
    Vector v;
    std::vector<std::size_t> capacities;
    for (int i = 0; i < count; ++i) {
        v.push_back(i);
        if (capacities.empty() || capacities.back() != v.capacity()) {
            capacities.push_back(v.capacity());
        }
    }
    return capacities;
}

struct three_more {
    template <class SizeType>
    SizeType operator()(SizeType current, SizeType minimum_extra, SizeType limit) const {
        return std::min<SizeType>(current + minimum_extra + 3, limit);
    }
};

template <template <class, class> class Container>
struct holds_with_allocator {
    Container<int, std::allocator<int>> values;
};

template <template <class> class Container>
struct holds_values {
    Container<int> values;
};

template <class Growth>
using growing_vector =
    bq::compact_vector<int, std::allocator<int>,
                       bq::compact_vector_options_t<boost::container::growth_factor<Growth>>>;

template <class Vector>
std::vector<int> values_of(Vector const& v) {
    std::vector<int> values;
    for (auto const& element : v) {
        values.push_back(element.value);
    }
    return values;
}

enum class guarantee { basic, strong };

template <class Operation>
void check_failures(guarantee promised, Operation operation) {
    for (std::size_t const reserved : {5u, 16u}) {
        for (bool const failing_move : {false, true}) {
            for (int failure = 0; failure < 24; ++failure) {
                allocation_log::reset();
                int const outside = fragile::live;
                {
                    counted_vector<fragile> v;
                    v.reserve(reserved);
                    for (int i = 0; i < 5; ++i) {
                        v.emplace_back(i);
                    }
                    std::vector<int> const before = values_of(v);
                    std::size_t const capacity = v.capacity();
                    fragile::reset();
                    (failing_move ? fragile::moves_before_throw : fragile::copies_before_throw) =
                        failure;
                    bool threw = false;
                    try {
                        operation(v);
                    } catch (std::runtime_error const&) {
                        threw = true;
                    }
                    fragile::reset();
                    BOOST_TEST(fragile::live - outside == static_cast<int>(v.size()));
                    BOOST_TEST(v.size() <= v.capacity());
                    if (threw && promised == guarantee::strong) {
                        BOOST_TEST(values_of(v) == before, boost::test_tools::per_element());
                        BOOST_TEST(v.capacity() == capacity);
                    }
                }
                BOOST_TEST(fragile::live == outside);
                BOOST_TEST(allocation_log::live_bytes() == 0u);
            }
        }
    }
}

template <class Vector, class Expected>
bool same_contents(Vector const& actual, Expected const& expected) {
    return actual.size() == expected.size() && actual.capacity() >= actual.size() &&
           std::ranges::equal(actual, expected);
}

template <class Vector, class Reference, class Generator>
void run_differential(std::mt19937& random, Vector& actual, Reference& expected, int steps,
                      Generator make_value) {
    auto pick = [&](std::size_t bound) {
        return std::uniform_int_distribution<std::size_t>(0, bound)(random);
    };
    for (int step = 0; step < steps; ++step) {
        std::size_t const position = pick(expected.size());
        std::size_t const count = pick(6);
        auto const value = make_value();
        switch (pick(15)) {
        case 0:
            actual.push_back(value);
            expected.push_back(value);
            break;
        case 1:
            actual.insert(actual.begin() + position, value);
            expected.insert(expected.begin() + position, value);
            break;
        case 2:
            actual.insert(actual.begin() + position, count, value);
            expected.insert(expected.begin() + position, count, value);
            break;
        case 3: {
            std::list values(count, value);
            actual.insert(actual.begin() + position, values.begin(), values.end());
            expected.insert(expected.begin() + position, values.begin(), values.end());
            break;
        }
        case 4:
            if (!expected.empty()) {
                std::size_t const index = pick(expected.size() - 1);
                actual.insert(actual.begin() + position, actual[index]);
                expected.insert(expected.begin() + position, expected[index]);
            }
            break;
        case 5:
            if (position < expected.size()) {
                actual.erase(actual.begin() + position);
                expected.erase(expected.begin() + position);
            }
            break;
        case 6: {
            std::size_t const last = std::min(expected.size(), position + count);
            actual.erase(actual.begin() + position, actual.begin() + last);
            expected.erase(expected.begin() + position, expected.begin() + last);
            break;
        }
        case 7:
            actual.resize(pick(24));
            expected.resize(actual.size());
            break;
        case 8:
            actual.resize(pick(24), value);
            expected.resize(actual.size(), value);
            break;
        case 9:
            actual.assign(count, value);
            expected.assign(count, value);
            break;
        case 10: {
            std::vector values(count * 3, value);
            actual.assign_range(values);
            expected.assign(values.begin(), values.end());
            break;
        }
        case 11:
            actual.reserve(pick(32));
            break;
        case 12:
            actual.shrink_to_fit();
            expected.shrink_to_fit();
            break;
        case 13:
            if (!expected.empty()) {
                actual.pop_back();
                expected.pop_back();
            }
            break;
        default:
            if (!expected.empty()) {
                std::size_t const index = pick(expected.size() - 1);
                actual.emplace(actual.begin() + position, actual[index]);
                expected.emplace(expected.begin() + position, expected[index]);
            }
            break;
        }
        BOOST_TEST_REQUIRE(same_contents(actual, expected));
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(compact_vector)

BOOST_AUTO_TEST_CASE(empty_vector_takes_two_words_and_allocates_nothing) {
    static_assert(sizeof(bq::compact_vector<int>) == 2 * sizeof(void*));
    static_assert(sizeof(counted_vector<int>) == 2 * sizeof(void*));

    allocation_log::reset();
    {
        counted_vector<int> v;
        counted_vector<int> with_allocator{counting_allocator<int>()};
        BOOST_TEST(v.empty());
        BOOST_TEST(v.size() == 0u);
        BOOST_TEST(v.capacity() == 0u);
        BOOST_TEST(v.data() == nullptr);
        BOOST_TEST(with_allocator.capacity() == 0u);
    }
    BOOST_TEST(allocation_log::allocations.empty());
    BOOST_TEST(allocation_log::deallocations.empty());
}

BOOST_AUTO_TEST_CASE(one_by_one_appends_grow_by_half) {
    allocation_log::reset();
    {
        counted_vector<int> v;
        std::vector<std::size_t> capacities;
        for (int i = 0; i < 13; ++i) {
            v.push_back(i);
            if (capacities.empty() || capacities.back() != v.capacity()) {
                capacities.push_back(v.capacity());
            }
        }
        BOOST_TEST(capacities == (std::vector<std::size_t>{1, 2, 3, 4, 6, 9, 13}),
                   boost::test_tools::per_element());
        BOOST_TEST(allocation_log::allocations.size() == 7u);
        BOOST_TEST(v.size() == 13u);
        for (int i = 0; i < 13; ++i) {
            BOOST_TEST(v[static_cast<std::size_t>(i)] == i);
        }
    }
    BOOST_TEST(allocation_log::deallocations.size() == 7u);
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(reallocation_copies_when_move_can_throw) {
    counted_vector<fragile> v;
    v.emplace_back(1);
    v.emplace_back(2);
    fragile::reset();
    v.emplace_back(3);
    BOOST_TEST(fragile::copies == 2);
    BOOST_TEST(fragile::moves == 0);
    BOOST_TEST(v[0].value == 1);
    BOOST_TEST(v[1].value == 2);
    BOOST_TEST(v[2].value == 3);
}

BOOST_AUTO_TEST_CASE(reallocating_push_back_gives_strong_guarantee) {
    allocation_log::reset();
    {
        counted_vector<fragile> v;
        for (int i = 0; i < 4; ++i) {
            v.emplace_back(i);
        }
        BOOST_TEST(v.capacity() == 4u);
        int const live = fragile::live;
        std::size_t const bytes = allocation_log::live_bytes();
        fragile::reset();
        fragile::copies_before_throw = 2;
        BOOST_CHECK_THROW(v.push_back(fragile(9)), std::runtime_error);
        fragile::reset();
        BOOST_TEST(fragile::live == live);
        BOOST_TEST(allocation_log::live_bytes() == bytes);
        BOOST_TEST(v.size() == 4u);
        BOOST_TEST(v.capacity() == 4u);
        for (int i = 0; i < 4; ++i) {
            BOOST_TEST(v[static_cast<std::size_t>(i)].value == i);
        }
    }
    BOOST_TEST(fragile::live == 0);
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(elements_are_accessible_and_iterable) {
    using vector = bq::compact_vector<int>;
    static_assert(std::same_as<vector::iterator, int*>);
    static_assert(std::same_as<vector::const_iterator, int const*>);
    static_assert(std::same_as<vector::reverse_iterator, std::reverse_iterator<int*>>);
    static_assert(std::contiguous_iterator<vector::iterator>);
    static_assert(std::contiguous_iterator<vector::const_iterator>);
    static_assert(std::ranges::contiguous_range<vector>);
    static_assert(std::ranges::sized_range<vector>);
    static_assert(std::ranges::contiguous_range<vector const>);

    vector v;
    for (int i = 1; i <= 3; ++i) {
        v.push_back(i);
    }
    vector const& c = v;
    BOOST_TEST(v.at(1) == 2);
    BOOST_TEST(c.at(2) == 3);
    BOOST_CHECK_THROW((void)v.at(3), std::out_of_range);
    BOOST_CHECK_THROW((void)c.at(3), std::out_of_range);
    BOOST_TEST(v.front() == 1);
    BOOST_TEST(c.back() == 3);
    BOOST_TEST(v.data() == &v.front());
    BOOST_TEST(std::ranges::equal(v, std::vector{1, 2, 3}));
    BOOST_TEST(std::ranges::equal(std::ranges::subrange(c.cbegin(), c.cend()),
                                  std::vector{1, 2, 3}));
    BOOST_TEST(std::ranges::equal(std::ranges::subrange(v.rbegin(), v.rend()), std::vector{3, 2, 1}));
    BOOST_TEST(std::ranges::equal(std::ranges::subrange(c.crbegin(), c.crend()),
                                  std::vector{3, 2, 1}));
    v.back() = 7;
    *v.begin() = 5;
    BOOST_TEST(std::ranges::equal(v, std::vector{5, 2, 7}));
}

BOOST_AUTO_TEST_CASE(reserve_prevents_reallocation) {
    allocation_log::reset();
    {
        counted_vector<int> v;
        v.reserve(0);
        BOOST_TEST(allocation_log::allocations.empty());
        v.reserve(10);
        BOOST_TEST(v.capacity() == 10u);
        BOOST_TEST(allocation_log::allocations.size() == 1u);
        v.reserve(5);
        BOOST_TEST(v.capacity() == 10u);
        int const* const data = v.data();
        for (int i = 0; i < 10; ++i) {
            v.push_back(i);
        }
        BOOST_TEST(v.data() == data);
        BOOST_TEST(allocation_log::allocations.size() == 1u);
        v.push_back(10);
        BOOST_TEST(allocation_log::allocations.size() == 2u);
        v.reserve(20);
        BOOST_TEST(v.capacity() == 20u);
        BOOST_TEST(std::ranges::equal(v, std::views::iota(0, 11)));
    }
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(max_size_allows_for_the_capacity_header) {
    bq::compact_vector<std::uint64_t, small_allocator<std::uint64_t>> v;
    BOOST_TEST(v.max_size() > 0u);
    BOOST_TEST(v.max_size() < 4u);
    BOOST_CHECK_THROW(v.reserve(v.max_size() + 1), std::length_error);
    v.reserve(v.max_size());
    BOOST_TEST(v.capacity() == v.max_size());
    BOOST_TEST(bq::compact_vector<int>().max_size() <= std::vector<int>().max_size());
}

BOOST_AUTO_TEST_CASE(clear_keeps_capacity_and_shrink_to_fit_releases_it) {
    allocation_log::reset();
    {
        counted_vector<fragile> v;
        v.reserve(8);
        for (int i = 0; i < 3; ++i) {
            v.emplace_back(i);
        }
        v.shrink_to_fit();
        BOOST_TEST(v.capacity() == 3u);
        BOOST_TEST(allocation_log::allocations.size() == 2u);
        BOOST_TEST(allocation_log::deallocations.size() == 1u);
        BOOST_TEST(v[0].value == 0);
        BOOST_TEST(v[2].value == 2);
        v.shrink_to_fit();
        BOOST_TEST(allocation_log::allocations.size() == 2u);

        v.clear();
        BOOST_TEST(v.empty());
        BOOST_TEST(v.capacity() == 3u);
        BOOST_TEST(fragile::live == 0);
        BOOST_TEST(allocation_log::deallocations.size() == 1u);

        v.shrink_to_fit();
        BOOST_TEST(v.capacity() == 0u);
        BOOST_TEST(v.data() == nullptr);
        BOOST_TEST(allocation_log::live_bytes() == 0u);
        v.shrink_to_fit();
        BOOST_TEST(allocation_log::allocations.size() == 2u);
    }
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(block_is_aligned_for_header_and_elements) {
    allocation_log::reset();
    {
        counted_vector<wide> wides;
        counted_vector<char> chars;
        for (int i = 0; i < 5; ++i) {
            wides.push_back(wide{i});
            chars.push_back('a');
            BOOST_TEST(bq::test::aligned_to(wides.data(), 64));
        }
        BOOST_TEST(wides.back().value == 4);
    }
    BOOST_TEST(!allocation_log::allocations.empty());
    for (auto const& call : allocation_log::allocations) {
        BOOST_TEST(call.alignment >= alignof(std::size_t));
    }
    BOOST_TEST(allocation_log::allocations.front().alignment == 64u);
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(incomplete_element_type_is_accepted_at_declaration) {
    allocation_log::reset();
    {
        recursive root{0, {}};
        root.children.push_back(recursive{1, {}});
        root.children.push_back(recursive{2, {}});
        root.children.front().children.push_back(recursive{11, {}});
        BOOST_TEST(root.children.size() == 2u);
        BOOST_TEST(root.children[0].children[0].value == 11);
        BOOST_TEST(root.children[1].value == 2);
    }
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(appending_an_own_element_survives_reallocation) {
    bq::compact_vector<std::string> v;
    v.push_back(bq::test::long_text('a'));
    v.push_back(v.front());
    BOOST_TEST(v.capacity() == 2u);
    v.emplace_back(v.back());
    std::string& last = v.emplace_back(v[1]);
    BOOST_TEST(&last == &v.back());
    BOOST_TEST(v.size() == 4u);
    for (auto const& s : v) {
        BOOST_TEST(s == bq::test::long_text('a'));
    }
}

BOOST_AUTO_TEST_CASE(constructors_match_std_vector) {
    counting_allocator<int> const allocator;

    bq::compact_vector<int> counted(3);
    BOOST_TEST(std::ranges::equal(counted, std::vector{0, 0, 0}));
    counted_vector<int> counted_with_allocator(2, allocator);
    BOOST_TEST(std::ranges::equal(counted_with_allocator, std::vector{0, 0}));

    bq::compact_vector<int> filled(3, 7);
    BOOST_TEST(std::ranges::equal(filled, std::vector{7, 7, 7}));
    counted_vector<int> filled_with_allocator(2, 5, allocator);
    BOOST_TEST(std::ranges::equal(filled_with_allocator, std::vector{5, 5}));

    std::list<int> const source{1, 2, 3};
    bq::compact_vector<int> from_iterators(source.begin(), source.end());
    BOOST_TEST(std::ranges::equal(from_iterators, source));
    BOOST_TEST(from_iterators.capacity() == 3u);
    std::istringstream input("4 5 6");
    counted_vector<int> from_input(std::istream_iterator<int>(input), std::istream_iterator<int>(),
                                   allocator);
    BOOST_TEST(std::ranges::equal(from_input, std::vector{4, 5, 6}));

    bq::compact_vector<int> from_range(std::from_range, std::views::iota(1, 5));
    BOOST_TEST(std::ranges::equal(from_range, std::vector{1, 2, 3, 4}));
    std::istringstream range_input("8 9");
    counted_vector<int> from_input_range(std::from_range, std::views::istream<int>(range_input),
                                         allocator);
    BOOST_TEST(std::ranges::equal(from_input_range, std::vector{8, 9}));

    bq::compact_vector<int> listed{1, 2};
    BOOST_TEST(std::ranges::equal(listed, std::vector{1, 2}));
    counted_vector<int> listed_with_allocator({3, 4}, allocator);
    BOOST_TEST(std::ranges::equal(listed_with_allocator, std::vector{3, 4}));

    bq::compact_vector<std::size_t> two_numbers(std::size_t{2}, std::size_t{9});
    BOOST_TEST(std::ranges::equal(two_numbers, std::vector<std::size_t>{9, 9}));
    static_assert(!std::is_convertible_v<std::size_t, bq::compact_vector<int>>);
}

BOOST_AUTO_TEST_CASE(assign_replaces_contents) {
    bq::compact_vector<std::string> v{"a", "b", "c"};
    v.assign(2, "x");
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"x", "x"}));
    v.assign(5, v[1]);
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>(5, "x")));
    v.reserve(8);
    v.assign(7, v.back());
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>(7, "x")));

    std::list<std::string> const source{"p", "q", "r"};
    v.assign(source.begin(), source.end());
    BOOST_TEST(std::ranges::equal(v, source));
    std::istringstream input("s t u v w x y z i j");
    v.assign(std::istream_iterator<std::string>(input), std::istream_iterator<std::string>());
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"s", "t", "u", "v", "w", "x", "y",
                                                              "z", "i", "j"}));
    std::istringstream short_input("k");
    v.assign(std::istream_iterator<std::string>(short_input), std::istream_iterator<std::string>());
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"k"}));

    v.assign({"m", "n"});
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"m", "n"}));
    v = {"o"};
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"o"}));

    v.assign_range(std::vector<std::string>(20, "w"));
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>(20, "w")));
    std::istringstream range_input("e f");
    v.assign_range(std::views::istream<std::string>(range_input));
    BOOST_TEST(std::ranges::equal(v, std::vector<std::string>{"e", "f"}));
}

BOOST_AUTO_TEST_CASE(insert_and_emplace_place_elements_before_the_position) {
    using strings = std::vector<std::string>;
    bq::compact_vector<std::string> v{"b", "d"};
    v.reserve(16);

    std::string const a = "a";
    auto it = v.insert(v.begin(), a);
    BOOST_TEST(*it == "a");
    it = v.insert(v.begin() + 2, std::string("c"));
    BOOST_TEST(*it == "c");
    it = v.emplace(v.end(), 3, 'e');
    BOOST_TEST(*it == "eee");
    BOOST_TEST(std::ranges::equal(v, strings{"a", "b", "c", "d", "eee"}));

    it = v.insert(v.begin() + 1, 2, v.back());
    BOOST_TEST(it - v.begin() == 1);
    BOOST_TEST(std::ranges::equal(v, strings{"a", "eee", "eee", "b", "c", "d", "eee"}));
    BOOST_TEST(v.insert(v.begin(), 0, "z") == v.begin());

    v.emplace(v.begin(), v.back());
    BOOST_TEST(v.front() == "eee");

    std::list<std::string> const source{"x", "y", "z"};
    it = v.insert(v.end() - 1, source.begin(), source.end());
    BOOST_TEST(*it == "x");
    std::istringstream input("i j");
    it = v.insert(v.begin() + 1, std::istream_iterator<std::string>(input),
                  std::istream_iterator<std::string>());
    BOOST_TEST(*it == "i");
    it = v.insert(v.begin(), {"0", "1"});
    BOOST_TEST(*it == "0");
    BOOST_TEST(std::ranges::equal(v, strings{"0", "1", "eee", "i", "j", "a", "eee", "eee", "b",
                                             "c", "d", "x", "y", "z", "eee"}));

    bq::compact_vector<std::string> grown{"m", "n"};
    grown.insert(grown.begin() + 1, 3, grown.front());
    BOOST_TEST(std::ranges::equal(grown, strings{"m", "m", "m", "m", "n"}));
    grown.emplace(grown.begin() + 2, grown.back());
    BOOST_TEST(std::ranges::equal(grown, strings{"m", "m", "n", "m", "m", "n"}));
    grown.shrink_to_fit();
    grown.insert(grown.begin() + 1, source.begin(), source.end());
    BOOST_TEST(std::ranges::equal(grown, strings{"m", "x", "y", "z", "m", "n", "m", "m", "n"}));
}

BOOST_AUTO_TEST_CASE(insert_range_and_append_range_accept_any_compatible_range) {
    bq::compact_vector<int> v{1, 5};
    auto it = v.insert_range(v.begin() + 1, std::views::iota(2, 5));
    BOOST_TEST(*it == 2);
    BOOST_TEST(std::ranges::equal(v, std::views::iota(1, 6)));
    std::istringstream input("0 -1");
    it = v.insert_range(v.begin(), std::views::istream<int>(input));
    BOOST_TEST(*it == 0);
    BOOST_TEST(std::ranges::equal(v, std::vector{0, -1, 1, 2, 3, 4, 5}));
    v.append_range(std::vector<long>{6, 7});
    std::istringstream more("8");
    v.append_range(std::views::istream<int>(more));
    BOOST_TEST(std::ranges::equal(v, std::vector{0, -1, 1, 2, 3, 4, 5, 6, 7, 8}));
}

BOOST_AUTO_TEST_CASE(erase_pop_back_and_resize_remove_or_add_elements) {
    using strings = std::vector<std::string>;
    bq::compact_vector<std::string> v{"a", "b", "c", "d", "e"};
    auto it = v.erase(v.cbegin() + 1);
    BOOST_TEST(*it == "c");
    it = v.erase(v.cbegin() + 1, v.cbegin() + 3);
    BOOST_TEST(*it == "e");
    BOOST_TEST(v.erase(v.cbegin(), v.cbegin()) == v.begin());
    BOOST_TEST(std::ranges::equal(v, strings{"a", "e"}));
    v.pop_back();
    BOOST_TEST(std::ranges::equal(v, strings{"a"}));

    v.resize(3);
    BOOST_TEST(std::ranges::equal(v, strings{"a", "", ""}));
    v.resize(5, v.front());
    BOOST_TEST(std::ranges::equal(v, strings{"a", "", "", "a", "a"}));
    v.resize(6, v.front());
    BOOST_TEST(std::ranges::equal(v, strings{"a", "", "", "a", "a", "a"}));
    std::size_t const capacity = v.capacity();
    v.resize(2);
    BOOST_TEST(std::ranges::equal(v, strings{"a", ""}));
    BOOST_TEST(v.capacity() == capacity);
    v.erase(v.begin(), v.end());
    BOOST_TEST(v.empty());
}

BOOST_AUTO_TEST_CASE(vectors_compare_lexicographically) {
    bq::compact_vector<int> const a{1, 2, 3};
    bq::compact_vector<int> const b{1, 2, 4};
    bq::compact_vector<int> const prefix{1, 2};
    BOOST_TEST((a == bq::compact_vector<int>{1, 2, 3}));
    BOOST_TEST((a != b));
    BOOST_TEST((a < b));
    BOOST_TEST((prefix < a));
    BOOST_TEST((b >= a));
    BOOST_TEST(((a <=> b) == std::strong_ordering::less));
    BOOST_TEST(((bq::compact_vector<int>() <=> bq::compact_vector<int>()) == 0));

    bq::compact_vector<double> const reals{1.0};
    static_assert(std::same_as<decltype(reals <=> reals), std::partial_ordering>);
    bq::compact_vector<less_only> const ordered{{1}, {2}};
    static_assert(std::same_as<decltype(ordered <=> ordered), std::weak_ordering>);
    BOOST_TEST((ordered > bq::compact_vector<less_only>{{1}}));
}

BOOST_AUTO_TEST_CASE(erase_and_erase_if_remove_matching_elements) {
    bq::compact_vector<int> v{1, 2, 3, 2, 4};
    BOOST_TEST(erase(v, 2) == 2u);
    BOOST_TEST(std::ranges::equal(v, std::vector{1, 3, 4}));
    BOOST_TEST(erase_if(v, [](int x) { return x % 2 == 1; }) == 2u);
    BOOST_TEST(std::ranges::equal(v, std::vector{4}));
    BOOST_TEST(bq::erase(v, 7) == 0u);
}

BOOST_AUTO_TEST_CASE(deduction_guides_match_std_vector) {
    std::list<int> const source{1, 2};
    bq::compact_vector from_iterators(source.begin(), source.end());
    static_assert(std::same_as<decltype(from_iterators), bq::compact_vector<int>>);
    bq::compact_vector from_range(std::from_range, std::views::iota(0L, 3L));
    static_assert(std::same_as<decltype(from_range), bq::compact_vector<long>>);
    std::pmr::polymorphic_allocator<int> allocator;
    bq::compact_vector with_allocator(source.begin(), source.end(), allocator);
    static_assert(std::same_as<decltype(with_allocator),
                               bq::compact_vector<int, std::pmr::polymorphic_allocator<int>>>);
    bq::compact_vector listed{1.5, 2.5};
    static_assert(std::same_as<decltype(listed), bq::compact_vector<double>>);
    bq::compact_vector filled(3u, 'c');
    static_assert(std::same_as<decltype(filled), bq::compact_vector<char>>);
}

BOOST_AUTO_TEST_CASE(vector_of_bool_is_an_ordinary_vector) {
    bq::compact_vector<bool> flags{true, false};
    static_assert(std::same_as<decltype(flags[0]), bool&>);
    static_assert(std::same_as<decltype(flags.data()), bool*>);
    bool& first = flags.front();
    first = false;
    flags.push_back(true);
    BOOST_TEST(std::ranges::equal(flags, std::vector{false, false, true}));
}

BOOST_AUTO_TEST_CASE(appending_and_resizing_give_strong_guarantee) {
    check_failures(guarantee::strong, [](auto& v) { v.push_back(fragile(9)); });
    check_failures(guarantee::strong, [](auto& v) {
        fragile const value(9);
        v.push_back(value);
    });
    check_failures(guarantee::strong, [](auto& v) { v.emplace(v.end(), 9); });
    check_failures(guarantee::strong, [](auto& v) { v.insert(v.end(), fragile(9)); });
    check_failures(guarantee::strong, [](auto& v) { v.resize(9); });
    check_failures(guarantee::strong, [](auto& v) { v.resize(9, v.front()); });
    check_failures(guarantee::strong, [](auto& v) { v.reserve(30); });
    check_failures(guarantee::strong, [](auto& v) { v.shrink_to_fit(); });
}

BOOST_AUTO_TEST_CASE(other_modifiers_leak_nothing_when_elements_throw) {
    std::vector<fragile> const source{7, 8, 9};
    check_failures(guarantee::basic, [](auto& v) { v.emplace(v.begin() + 1, 9); });
    check_failures(guarantee::basic, [](auto& v) { v.insert(v.begin() + 1, v.back()); });
    check_failures(guarantee::basic, [](auto& v) { v.insert(v.begin() + 1, 3, v.back()); });
    check_failures(guarantee::basic, [](auto& v) { v.insert(v.begin() + 4, 3, v.back()); });
    check_failures(guarantee::basic,
                   [&](auto& v) { v.insert(v.begin() + 2, source.begin(), source.end()); });
    check_failures(guarantee::basic,
                   [&](auto& v) { v.insert(v.begin() + 4, source.begin(), source.end()); });
    check_failures(guarantee::basic, [](auto& v) {
        std::istringstream input("7 8 9");
        v.insert_range(v.begin() + 1, std::views::istream<int>(input));
    });
    check_failures(guarantee::basic, [&](auto& v) { v.append_range(source); });
    check_failures(guarantee::basic, [](auto& v) { v.assign(3, fragile(9)); });
    check_failures(guarantee::basic, [](auto& v) { v.assign(12, fragile(9)); });
    check_failures(guarantee::basic, [&](auto& v) { v.assign_range(source); });
    check_failures(guarantee::basic, [](auto& v) {
        std::istringstream input("7 8 9 10 11 12 13");
        v.assign_range(std::views::istream<int>(input));
    });
    check_failures(guarantee::basic, [](auto& v) { v.erase(v.begin() + 1); });
    check_failures(guarantee::basic, [](auto& v) { v.erase(v.begin(), v.begin() + 2); });
}

BOOST_AUTO_TEST_CASE(throwing_constructors_leak_nothing) {
    std::vector<fragile> const source{7, 8, 9};
    for (int failure = 0; failure < 4; ++failure) {
        allocation_log::reset();
        fragile::reset();
        fragile::copies_before_throw = failure;
        auto attempt = [](auto construct) {
            try {
                construct();
            } catch (std::runtime_error const&) {
            }
        };
        attempt([&] { counted_vector<fragile>(3, source.front()); });
        fragile::copies_before_throw = failure;
        attempt([&] { counted_vector<fragile>(source.begin(), source.end()); });
        fragile::copies_before_throw = failure;
        attempt([&] { counted_vector<fragile>(std::from_range, source); });
        fragile::copies_before_throw = failure;
        attempt([&] { counted_vector<fragile>({fragile(1), fragile(2), fragile(3)}); });
        fragile::reset();
        BOOST_TEST(fragile::live == 3);
        BOOST_TEST(allocation_log::live_bytes() == 0u);
    }
}

BOOST_AUTO_TEST_CASE(random_operations_match_std_vector) {
    std::mt19937 random(20261027);
    int counter = 0;
    for (int round = 0; round < 20; ++round) {
        bq::compact_vector<int> numbers;
        std::vector<int> expected_numbers;
        run_differential(random, numbers, expected_numbers, 200, [&] { return ++counter; });

        allocation_log::reset();
        {
            counted_vector<std::string> texts;
            std::vector<std::string> expected_texts;
            run_differential(random, texts, expected_texts, 200,
                             [&] { return bq::test::long_text(static_cast<char>('a' + ++counter % 26)); });
        }
        BOOST_TEST(allocation_log::live_bytes() == 0u);
    }
}

BOOST_AUTO_TEST_CASE(copy_construction_selects_the_allocator) {
    allocation_log::reset();
    {
        sticky_vector<std::string> const source({"a", "b", "c"}, tagged_allocator<std::string, false>(1));
        sticky_vector<std::string> const copy(source);
        BOOST_TEST(std::ranges::equal(copy, source));
        BOOST_TEST(copy.get_allocator().id == 101);
        BOOST_TEST(copy.capacity() == 3u);

        sticky_vector<std::string> const with_allocator(source, tagged_allocator<std::string, false>(2));
        BOOST_TEST(std::ranges::equal(with_allocator, source));
        BOOST_TEST(with_allocator.get_allocator().id == 2);

        sticky_vector<std::string> const empty;
        sticky_vector<std::string> const empty_copy(empty);
        BOOST_TEST(empty_copy.capacity() == 0u);
        BOOST_TEST(allocation_log::allocations.size() == 3u);
    }
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(move_construction_steals_the_block_unless_allocators_differ) {
    static_assert(std::is_nothrow_move_constructible_v<bq::compact_vector<int>>);
    static_assert(std::is_nothrow_move_constructible_v<sticky_vector<int>>);

    using allocator = tagged_allocator<fragile, false>;
    allocation_log::reset();
    {
        sticky_vector<fragile> source({1, 2, 3}, allocator(1));
        fragile const* const data = source.data();
        fragile::reset();
        sticky_vector<fragile> moved(std::move(source));
        BOOST_TEST(moved.data() == data);
        BOOST_TEST(moved.get_allocator().id == 1);
        BOOST_TEST(source.empty());
        BOOST_TEST(source.capacity() == 0u);

        sticky_vector<fragile> same(std::move(moved), allocator(1));
        BOOST_TEST(same.data() == data);
        BOOST_TEST(fragile::moves == 0);

        sticky_vector<fragile> other(std::move(same), allocator(2));
        BOOST_TEST(other.data() != data);
        BOOST_TEST(other.get_allocator().id == 2);
        BOOST_TEST(fragile::moves == 3);
        BOOST_TEST(values_of(other) == (std::vector{1, 2, 3}), boost::test_tools::per_element());
        fragile::reset();
    }
    BOOST_TEST(fragile::live == 0);
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

template <class Vector>
void check_copy_assignment(int expected_id) {
    using allocator = typename Vector::allocator_type;
    allocation_log::reset();
    {
        Vector const source({"a", "b", "c"}, allocator(1));
        Vector target({"x"}, allocator(2));
        target = source;
        BOOST_TEST(std::ranges::equal(target, source));
        BOOST_TEST(target.get_allocator().id == expected_id);

        Vector large({"p", "q", "r", "s", "t"}, allocator(3));
        large = source;
        BOOST_TEST(std::ranges::equal(large, source));

        auto const& same = target;
        target = same;
        BOOST_TEST(std::ranges::equal(target, source));
    }
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(copy_assignment_follows_propagate_on_copy_assignment) {
    check_copy_assignment<propagating_vector<std::string>>(1);
    check_copy_assignment<sticky_vector<std::string>>(2);
}

BOOST_AUTO_TEST_CASE(throwing_copies_leak_nothing) {
    counted_vector<fragile> const few{7, 8, 9};
    counted_vector<fragile> const many(12, fragile(6));
    check_failures(guarantee::basic, [&](auto& v) { v = few; });
    check_failures(guarantee::basic, [&](auto& v) { v = many; });
    for (int failure = 0; failure < 4; ++failure) {
        allocation_log::reset();
        fragile::reset();
        fragile::copies_before_throw = failure;
        try {
            counted_vector<fragile> const copy(few);
        } catch (std::runtime_error const&) {
        }
        fragile::reset();
        BOOST_TEST(fragile::live == 15);
        BOOST_TEST(allocation_log::live_bytes() == 0u);
    }
}

BOOST_AUTO_TEST_CASE(move_assignment_steals_the_block_unless_allocators_differ) {
    static_assert(std::is_nothrow_move_assignable_v<bq::compact_vector<int>>);
    static_assert(std::is_nothrow_move_assignable_v<propagating_vector<int>>);
    static_assert(!std::is_nothrow_move_assignable_v<sticky_vector<int>>);

    allocation_log::reset();
    {
        using allocator = tagged_allocator<fragile, true>;
        propagating_vector<fragile> source({1, 2, 3}, allocator(1));
        propagating_vector<fragile> target({8, 9}, allocator(2));
        fragile const* const data = source.data();
        fragile::reset();
        target = std::move(source);
        BOOST_TEST(target.data() == data);
        BOOST_TEST(target.get_allocator().id == 1);
        BOOST_TEST(source.empty());
        BOOST_TEST(fragile::moves == 0);
    }
    {
        using allocator = tagged_allocator<fragile, false>;
        sticky_vector<fragile> source({1, 2, 3}, allocator(1));
        sticky_vector<fragile> same({8, 9}, allocator(1));
        fragile const* const data = source.data();
        fragile::reset();
        same = std::move(source);
        BOOST_TEST(same.data() == data);
        BOOST_TEST(fragile::moves == 0);

        sticky_vector<fragile> other({8, 9}, allocator(2));
        other = std::move(same);
        BOOST_TEST(other.get_allocator().id == 2);
        BOOST_TEST(other.data() != data);
        BOOST_TEST(fragile::moves == 3);
        BOOST_TEST(values_of(other) == (std::vector{1, 2, 3}), boost::test_tools::per_element());

        auto& self = other;
        other = std::move(self);
        BOOST_TEST(other.size() <= other.capacity());
        fragile::reset();
    }
    BOOST_TEST(fragile::live == 0);
    BOOST_TEST(allocation_log::live_bytes() == 0u);
}

BOOST_AUTO_TEST_CASE(swap_exchanges_blocks_and_follows_propagate_on_swap) {
    static_assert(std::is_nothrow_swappable_v<bq::compact_vector<int>>);
    static_assert(std::is_nothrow_swappable_v<propagating_vector<int>>);
    static_assert(!std::is_nothrow_swappable_v<sticky_vector<int>>);

    using propagating = tagged_allocator<int, true>;
    propagating_vector<int> a({1, 2}, propagating(1));
    propagating_vector<int> b({3}, propagating(2));
    int const* const a_data = a.data();
    a.swap(b);
    BOOST_TEST(b.data() == a_data);
    BOOST_TEST(std::ranges::equal(a, std::vector{3}));
    BOOST_TEST(a.get_allocator().id == 2);
    BOOST_TEST(b.get_allocator().id == 1);
    swap(a, b);
    BOOST_TEST(std::ranges::equal(a, std::vector{1, 2}));
    BOOST_TEST(a.get_allocator().id == 1);

    using sticky = tagged_allocator<int, false>;
    sticky_vector<int> c({1, 2}, sticky(1));
    sticky_vector<int> d({3}, sticky(1));
    std::ranges::swap(c, d);
    BOOST_TEST(std::ranges::equal(c, std::vector{3}));
    BOOST_TEST(std::ranges::equal(d, std::vector{1, 2}));

    bq::compact_vector<int> e{4};
    bq::compact_vector<int> empty;
    std::swap(e, empty);
    BOOST_TEST(e.capacity() == 0u);
    BOOST_TEST(std::ranges::equal(empty, std::vector{4}));
}

BOOST_AUTO_TEST_CASE(pmr_resource_reaches_the_elements) {
    using strings = bq::compact_vector<std::pmr::string, std::pmr::polymorphic_allocator<std::pmr::string>>;
    static_assert(sizeof(strings) == 3 * sizeof(void*));

    auto text = [](char c) {
        std::string const s = bq::test::long_text(c);
        return std::pmr::string(s.begin(), s.end());
    };
    bq::test::counting_resource resource;
    bq::test::counting_resource other_resource;
    {
        strings v(&resource);
        v.push_back(text('a'));
        v.emplace_back(text('b'));
        v.insert(v.begin(), text('c'));
        v.resize(5);
        for (auto const& s : v) {
            BOOST_TEST(s.get_allocator().resource() == &resource);
        }

        strings const copy(v);
        BOOST_TEST(copy.get_allocator().resource() == std::pmr::get_default_resource());

        strings moved(std::move(v), &other_resource);
        BOOST_TEST(moved.get_allocator().resource() == &other_resource);
        for (auto const& s : moved) {
            BOOST_TEST(s.get_allocator().resource() == &other_resource);
        }
        BOOST_TEST(moved[1] == text('a'));
    }
    BOOST_TEST(resource.live() == 0u);
    BOOST_TEST(other_resource.live() == 0u);
}

BOOST_AUTO_TEST_CASE(growth_factor_option_chooses_the_schedule) {
    using capacities = std::vector<std::size_t>;
    BOOST_TEST(capacities_of_appends<growing_vector<boost::container::growth_factor_100>>(16) ==
                   (capacities{1, 2, 4, 8, 16}),
               boost::test_tools::per_element());
    BOOST_TEST(capacities_of_appends<growing_vector<boost::container::growth_factor_50>>(13) ==
                   (capacities{1, 2, 3, 4, 6, 9, 13}),
               boost::test_tools::per_element());
    BOOST_TEST(capacities_of_appends<growing_vector<boost::container::growth_factor_60>>(22) ==
                   (capacities{1, 2, 3, 4, 6, 9, 14, 22}),
               boost::test_tools::per_element());
    BOOST_TEST(capacities_of_appends<growing_vector<three_more>>(16) == (capacities{4, 8, 12, 16}),
               boost::test_tools::per_element());
    BOOST_TEST(capacities_of_appends<bq::compact_vector<int>>(13) ==
                   (capacities{1, 2, 3, 4, 6, 9, 13}),
               boost::test_tools::per_element());

    growing_vector<three_more> v(2, 7);
    v.insert(v.begin(), 5, 1);
    BOOST_TEST(v.capacity() == 10u);
}

BOOST_AUTO_TEST_CASE(defaulted_options_match_template_template_parameters) {
    holds_with_allocator<bq::compact_vector> pair;
    holds_values<bq::compact_vector> single;
    pair.values.push_back(1);
    single.values.push_back(2);
    static_assert(std::same_as<decltype(single.values), bq::compact_vector<int>>);
    static_assert(std::same_as<bq::compact_vector<int, std::allocator<int>, void>,
                               bq::compact_vector<int>>);
    BOOST_TEST(pair.values.front() + single.values.front() == 3);
}

BOOST_AUTO_TEST_SUITE_END()
