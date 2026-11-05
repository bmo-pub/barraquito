#include <bq/ordered_multimap.hpp>

#include "support.hpp"

#include <bq/tree.hpp>

#include <boost/container/small_vector.hpp>
#include <boost/container/vector.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

template <template <class, class> class OrderContainer>
struct order {
    template <class T, class Allocator>
    using container = OrderContainer<T, Allocator>;

    template <class Key, class Mapped, class Hash = std::hash<Key>,
              class KeyEqual = std::equal_to<Key>,
              class Allocator = std::allocator<std::pair<Key const, Mapped>>,
              std::size_t IndexThreshold = 16>
    using multimap = bq::ordered_multimap<Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer,
                                          IndexThreshold>;

    template <class Key, class Mapped, class Hash = std::hash<Key>,
              class KeyEqual = std::equal_to<Key>,
              class Allocator = std::allocator<std::pair<Key const, Mapped>>,
              std::size_t IndexThreshold = 16>
    using map =
        bq::ordered_map<Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer, IndexThreshold>;

    template <class T>
    using forest = multimap<std::string, T>;
};

template <class T, class Allocator>
using small_order = boost::container::small_vector<T, 4, Allocator>;

using default_order = order<bq::compact_vector>;
using heap_order_containers =
    boost::mpl::list<default_order, order<std::vector>, order<boost::container::vector>>;
using order_containers = boost::mpl::list<default_order, order<std::vector>,
                                          order<boost::container::vector>, order<small_order>>;

template <class Order>
struct recursive {
    typename Order::template multimap<std::string, recursive> children;
    int value = 0;

    friend bool operator==(recursive const&, recursive const&) = default;
};

template <class Order>
struct recursive_unique {
    typename Order::template map<std::string, recursive_unique> children;
};

template <class Order>
using multimap = typename Order::template multimap<std::string, int>;

template <class Order>
using map = typename Order::template map<std::string, int>;

template <class Order, std::size_t Threshold>
using small_multimap =
    typename Order::template multimap<std::string, int, std::hash<std::string>,
                                      std::equal_to<std::string>,
                                      std::allocator<std::pair<std::string const, int>>, Threshold>;

template <class Order>
using pmr_multimap = typename Order::template multimap<
    std::pmr::string, std::pmr::string, std::hash<std::pmr::string>,
    std::equal_to<std::pmr::string>,
    std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, std::pmr::string>>, 4>;

struct string_hash {
    using is_transparent = void;

    std::size_t operator()(std::string_view key) const noexcept {
        return std::hash<std::string_view>{}(key);
    }
};

template <class Order>
using transparent_multimap =
    typename Order::template multimap<std::string, int, string_hash, std::equal_to<>,
                                      std::allocator<std::pair<std::string const, int>>, 4>;

struct constant_hash {
    std::size_t operator()(std::string const&) const noexcept { return 7; }
};

template <class Order>
using colliding_multimap =
    typename Order::template multimap<std::string, int, constant_hash, std::equal_to<std::string>,
                                      std::allocator<std::pair<std::string const, int>>, 2>;

using default_multimap = multimap<default_order>;
using default_map = map<default_order>;

static_assert(std::is_same_v<default_multimap, bq::ordered_multimap<std::string, int>>);
static_assert(sizeof(default_multimap) == 3 * sizeof(void*));
static_assert(sizeof(pmr_multimap<default_order>) == 4 * sizeof(void*));
static_assert(std::is_nothrow_move_constructible_v<default_multimap>);
static_assert(std::is_nothrow_move_constructible_v<recursive<default_order>>);
static_assert(std::is_nothrow_move_assignable_v<default_multimap>);
static_assert(std::is_nothrow_swappable_v<default_multimap>);
static_assert(std::random_access_iterator<default_multimap::iterator>);
static_assert(std::random_access_iterator<default_multimap::const_iterator>);
static_assert(std::forward_iterator<default_multimap::key_iterator>);
static_assert(std::ranges::random_access_range<default_multimap>);
static_assert(std::is_convertible_v<default_multimap::iterator, default_multimap::const_iterator>);
static_assert(!std::is_convertible_v<default_multimap::const_iterator, default_multimap::iterator>);
static_assert(
    std::uses_allocator_v<pmr_multimap<default_order>, std::pmr::polymorphic_allocator<>>);
static_assert(std::is_same_v<decltype(std::declval<default_multimap&>().emplace_back("k", 1)),
                             default_multimap::reference>);
static_assert(std::is_same_v<decltype(std::declval<default_map&>().emplace_back("k", 1)),
                             std::pair<default_map::iterator, bool>>);
static_assert(std::is_nothrow_move_constructible_v<multimap<order<std::vector>>>);
static_assert(std::is_nothrow_move_constructible_v<multimap<order<boost::container::vector>>>);
static_assert(std::is_nothrow_move_constructible_v<recursive<order<std::vector>>>);
static_assert(std::is_nothrow_move_constructible_v<multimap<order<small_order>>>);

template <class Map>
std::vector<std::pair<typename Map::key_type, typename Map::mapped_type>> contents(Map const& map) {
    return {map.begin(), map.end()};
}

template <class Map>
std::vector<int> values_for(Map const& map, std::string const& key) {
    std::vector<int> values;
    for (auto const& [k, v] : map.equal_range(key)) {
        values.push_back(v);
    }
    std::ranges::sort(values);
    return values;
}

template <class Map>
Map numbered(int count) {
    Map map;
    for (int i = 0; i < count; ++i) {
        map.emplace_back(std::to_string(i), i);
    }
    return map;
}

class failing_resource : public std::pmr::memory_resource {
public:
    std::size_t allocations = 0;
    std::size_t live = 0;
    std::size_t fail_at = static_cast<std::size_t>(-1);

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (allocations == fail_at) {
            throw std::bad_alloc();
        }
        ++allocations;
        ++live;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        --live;
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }
};

template <class T, class Allocator>
class constructor_allocating_vector : public std::vector<T, Allocator> {
    using traits = std::allocator_traits<Allocator>;

public:
    explicit constructor_allocating_vector(Allocator const& alloc)
        : std::vector<T, Allocator>(alloc), guard_(allocate_guard()) {}

    constructor_allocating_vector(constructor_allocating_vector&& other) noexcept
        : std::vector<T, Allocator>(std::move(other)), guard_(allocate_guard()) {}

    ~constructor_allocating_vector() {
        Allocator alloc = this->get_allocator();
        traits::deallocate(alloc, guard_, 1);
    }

private:
    T* allocate_guard() {
        Allocator alloc = this->get_allocator();
        return traits::allocate(alloc, 1);
    }

    T* guard_;
};

template <class T, class Allocator>
struct failing_insert_vector : std::vector<T, Allocator> {
    static inline std::size_t inserts_before_failure = static_cast<std::size_t>(-1);

    using std::vector<T, Allocator>::vector;

    auto insert(typename std::vector<T, Allocator>::const_iterator pos, T const& value) {
        if (inserts_before_failure == 0) {
            throw std::bad_alloc();
        }
        --inserts_before_failure;
        return std::vector<T, Allocator>::insert(pos, value);
    }
};

struct throwing_hash {
    static inline std::string poison = "poison";

    std::size_t operator()(std::string const& key) const {
        if (key == poison) {
            throw std::runtime_error("hash");
        }
        return std::hash<std::string>{}(key);
    }
};

template <class Functor>
struct throwing_assignment : Functor {
    static inline bool fail = false;

    throwing_assignment() = default;
    throwing_assignment(throwing_assignment const&) = default;

    throwing_assignment& operator=(throwing_assignment const&) {
        if (fail) {
            throw std::runtime_error("assignment");
        }
        return *this;
    }
};

using throwing_hash_assignment = throwing_assignment<std::hash<std::string>>;
using throwing_key_eq_assignment = throwing_assignment<std::equal_to<std::string>>;

template <class Order, class Hash, class KeyEqual>
using assignment_multimap =
    typename Order::template multimap<std::string, int, Hash, KeyEqual,
                                      std::allocator<std::pair<std::string const, int>>, 4>;

template <class Order>
using throwing_hash_multimap =
    typename Order::template multimap<std::string, int, throwing_hash, std::equal_to<std::string>,
                                      std::allocator<std::pair<std::string const, int>>, 4>;

struct throws_on_construction {
    explicit throws_on_construction(int value) : value(value) {
        if (value < 0) {
            throw std::runtime_error("mapped");
        }
    }

    int value;

    friend bool operator==(throws_on_construction const&, throws_on_construction const&) = default;
};

template <class T, class Allocator>
struct without_reserve : std::vector<T, Allocator> {
    using std::vector<T, Allocator>::vector;
    void reserve(std::size_t) = delete;
};

template <class T, class Allocator>
struct without_data : std::vector<T, Allocator> {
    using std::vector<T, Allocator>::vector;
    void data() = delete;
};

static_assert(bq::order_container<bq::compact_vector<int*>>);
static_assert(bq::order_container<std::vector<int*>>);
static_assert(bq::order_container<boost::container::vector<int*>>);
static_assert(bq::order_container<small_order<int*, std::allocator<int*>>>);
static_assert(!bq::order_container<without_reserve<int*, std::allocator<int*>>>);
static_assert(!bq::order_container<without_data<int*, std::allocator<int*>>>);

template <class T, class Allocator>
using doubling_vector =
    bq::compact_vector<T, Allocator,
                       bq::compact_vector_options_t<
                           boost::container::growth_factor<boost::container::growth_factor_100>>>;

template <class Map, class Key>
void check_find_nth(Map& map, Key const& key) {
    std::vector<typename Map::iterator> occurrences;
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (it->first == key) {
            occurrences.push_back(it);
        }
    }
    auto const count = std::ssize(occurrences);
    auto const& const_map = map;
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    auto const highest = std::numeric_limits<std::ptrdiff_t>::max();
    for (std::ptrdiff_t index : {lowest, -count - 1, -count, std::ptrdiff_t{-2}, std::ptrdiff_t{-1},
                                 std::ptrdiff_t{0}, std::ptrdiff_t{1}, count - 1, count, highest}) {
        auto const expected = index >= 0 && index < count    ? occurrences[index]
                              : index < 0 && index >= -count ? occurrences[count + index]
                                                             : map.end();
        BOOST_TEST((map.find_nth(key, index) == expected));
        BOOST_TEST((const_map.find_nth(key, index) == typename Map::const_iterator(expected)));
    }
}

template <class Order>
using probed_multimap = typename Order::template multimap<
    std::string, int, std::hash<std::string>, std::equal_to<std::string>,
    std::pmr::polymorphic_allocator<std::pair<std::string const, int>>, 4>;

template <class Map>
Map reserved(failing_resource& resource) {
    Map map(&resource);
    map.reserve(64);
    return map;
}

template <class Map>
std::size_t blocks_without_entries() {
    failing_resource resource;
    auto const map = reserved<Map>(resource);
    return resource.live;
}

template <class Map>
bool indexed(Map const& map, failing_resource const& resource) {
    return resource.live > blocks_without_entries<Map>() + map.size();
}

template <class Map>
void append(Map& map, std::string_view keys) {
    for (char key : keys) {
        map.emplace_back(key == '_' ? std::string() : std::string(1, key),
                         static_cast<int>(map.size()));
    }
}

template <class Map>
void check_lookups(Map& map) {
    for (std::string key : {"", "a", "b", "missing"}) {
        std::vector<int> expected;
        for (auto const& [k, v] : map) {
            if (k == key) {
                expected.push_back(v);
            }
        }
        BOOST_TEST(map.count(key) == expected.size());
        BOOST_TEST(map.contains(key) == !expected.empty());
        auto const first = map.find(key);
        BOOST_TEST((first == map.end()) == expected.empty());
        BOOST_TEST((first == map.end() || first->first == key));
        std::vector<int> found;
        for (auto const& [k, v] : map.equal_range(key)) {
            found.push_back(v);
        }
        std::ranges::sort(found);
        BOOST_TEST((found == expected));
        check_find_nth(map, key);
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(ordered_multimap)

BOOST_AUTO_TEST_CASE_TEMPLATE(recursive_type_supports_every_operation, Order, order_containers) {
    recursive<Order> root;
    BOOST_TEST(root.children.empty());
    root.children.emplace_back("b").second.value = 2;
    root.children.emplace(root.children.begin(), "a")->second.value = 1;
    root.children.insert(root.children.end(), {"c", recursive<Order>{}});
    root.children.push_back({"c", recursive<Order>{}});
    root.children.insert(root.children.begin() + 1,
                         {std::pair<std::string const, recursive<Order>>("x", {})});
    root.children.front().second.children.emplace_back("nested").second.value = 7;
    root.children.reserve(10);
    root.children.shrink_to_fit();

    BOOST_TEST(root.children.size() == 5u);
    BOOST_TEST(root.children.max_size() >= root.children.size());
    BOOST_TEST(root.children[0].first == "a");
    BOOST_TEST(root.children.at(2).first == "b");
    BOOST_TEST(root.children.back().first == "c");
    BOOST_TEST(root.children.rbegin()->first == "c");
    BOOST_TEST((std::distance(root.children.rbegin(), root.children.rend()) == 5));
    BOOST_TEST((std::distance(root.children.cbegin(), root.children.cend()) == 5));
    BOOST_TEST(root.children.find("b")->second.value == 2);
    BOOST_TEST(root.children.count("c") == 2u);
    BOOST_TEST(root.children.contains("x"));
    BOOST_TEST(std::ranges::distance(root.children.equal_range("c")) == 2);

    root.children.rekey(root.children.begin() + 1, "y");
    BOOST_TEST(root.children.contains("y"));
    BOOST_TEST(root.children.erase("c") == 2u);
    root.children.pop_back();
    root.children.erase(root.children.begin() + 1);
    BOOST_TEST(root.children.size() == 1u);

    recursive<Order> copy = root;
    BOOST_TEST((copy == root));
    copy.children.front().second.children.front().second.value = 8;
    BOOST_TEST((copy != root));

    recursive<Order> moved = std::move(copy);
    std::swap(moved, root);
    BOOST_TEST(root.children.front().second.children.front().second.value == 8);
    root = moved;
    BOOST_TEST((root == moved));
    root.children.erase(root.children.begin(), root.children.end());
    root.children.clear();
    BOOST_TEST(root.children.empty());
    BOOST_TEST((root.children.get_allocator() ==
                std::allocator<std::pair<std::string const, recursive<Order>>>()));
    BOOST_TEST(root.children.hash_function()("k") == std::hash<std::string>{}("k"));
    BOOST_TEST(root.children.key_eq()("k", "k"));

    recursive_unique<Order> unique;
    BOOST_TEST(unique.children.try_emplace(unique.children.end(), "a").second);
    BOOST_TEST(!unique.children.emplace_back("a").second);
    BOOST_TEST(unique.children.rekey(unique.children.begin(), "b"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_container_allocates_only_what_its_order_container_does, Order,
                              order_containers) {
    using bare_order =
        typename Order::template container<void*, std::pmr::polymorphic_allocator<void*>>;
    bq::test::counting_resource baseline;
    bare_order empty_order{typename bare_order::allocator_type(&baseline)};
    auto const order_constructed = baseline.allocations.size();
    bare_order moved_order(std::move(empty_order));
    auto const order_moved = baseline.allocations.size();

    bq::test::counting_resource resource;
    pmr_multimap<Order> map(&resource);
    BOOST_TEST(resource.allocations.size() == order_constructed);
    BOOST_TEST((map.begin() == map.end()));
    BOOST_TEST((map.find("missing") == map.end()));
    BOOST_TEST(map.count("missing") == 0u);
    BOOST_TEST(map.erase("missing") == 0u);
    pmr_multimap<Order> moved(std::move(map));
    BOOST_TEST(resource.allocations.size() == order_moved);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keeps_user_order_and_inserts_at_any_position, Order,
                              order_containers) {
    multimap<Order> map;
    map.emplace_back("b", 2);
    map.emplace(map.begin(), "a", 1);
    map.emplace(map.end(), "d", 4);
    map.insert(map.begin() + 2, {"c", 3});
    BOOST_TEST((contents(map) ==
                std::vector<std::pair<std::string, int>>{{"a", 1}, {"b", 2}, {"c", 3}, {"d", 4}}));
    BOOST_TEST((map.end() - map.begin() == 4));
    BOOST_TEST((map.begin() + 3)->first == "d");
    BOOST_TEST((map.begin()[1].first == "b"));
    BOOST_TEST((map.begin() < map.end()));
    BOOST_TEST_REQUIRE((std::prev(map.end())->first == "d"));
    BOOST_CHECK_THROW((void)map.at(4), std::out_of_range);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(duplicates_are_kept_and_found, Order, order_containers) {
    multimap<Order> map{{"x", 1}, {"y", 2}, {"x", 3}};
    BOOST_TEST(map.size() == 3u);
    BOOST_TEST(map.count("x") == 2u);
    BOOST_TEST((values_for(map, "x") == std::vector<int>{1, 3}));
    BOOST_TEST(map.find("x")->first == "x");
    BOOST_TEST(!map.contains("z"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(references_stay_valid_until_the_element_is_erased, Order,
                              order_containers) {
    auto map = numbered<multimap<Order>>(10);
    auto& fifth = map[5];
    auto* const fifth_address = &fifth;

    for (int i = 0; i < 100; ++i) {
        map.emplace(map.begin() + i % 3, "new" + std::to_string(i), -i);
    }
    BOOST_TEST(&*map.find("5") == fifth_address);
    BOOST_TEST(fifth.first == "5");

    map.erase(map.find("4"));
    map.erase("new3");
    map.erase(map.begin(), map.begin() + 10);
    BOOST_TEST(&*map.find("5") == fifth_address);

    map.reserve(map.capacity() * 4);
    BOOST_TEST(&*map.find("5") == fifth_address);
    map.shrink_to_fit();
    BOOST_TEST(&*map.find("5") == fifth_address);
    BOOST_TEST(fifth.second == 5);

    auto moved = std::move(map);
    BOOST_TEST(&*moved.find("5") == fifth_address);
    BOOST_TEST(map.empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(
    iterators_before_an_insert_position_survive_an_insert_without_reallocation, Order,
    order_containers) {
    for (int const size : {3, 40}) {
        auto map = numbered<small_multimap<Order, 4>>(size);
        map.reserve(map.size() + 10);
        auto const first = map.begin();
        auto const second = map.begin() + 1;
        for (int i = 0; i < 10; ++i) {
            map.emplace(map.begin() + 2, "new" + std::to_string(i), -i);
        }
        BOOST_TEST(first->first == "0");
        BOOST_TEST(second->first == "1");
        BOOST_TEST((first == map.begin()));
        BOOST_TEST((second - first == 1));
        BOOST_TEST(map[2].first == "new9");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(iterators_before_an_erase_point_survive_erase, Order,
                              order_containers) {
    for (int const size : {6, 40}) {
        auto map = numbered<small_multimap<Order, 4>>(size);
        auto const first = map.begin();
        auto const second = map.begin() + 1;
        map.erase(map.begin() + 2);
        map.erase(map.begin() + 2, map.begin() + 4);
        BOOST_TEST(first->first == "0");
        BOOST_TEST(second->first == "1");
        BOOST_TEST(map[2].first == "5");
        BOOST_TEST((second - map.begin() == 1));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_container_begin_equals_end, Order, order_containers) {
    multimap<Order> map;
    multimap<Order> const& const_map = map;
    BOOST_TEST((map.begin() == map.end()));
    BOOST_TEST((const_map.begin() == const_map.end()));
    BOOST_TEST((map.end() - map.begin() == 0));
    BOOST_TEST((map.rbegin() == map.rend()));
    BOOST_TEST(std::ranges::distance(map) == 0);
    map.reserve(4);
    BOOST_TEST((map.begin() == map.end()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lookup_agrees_below_and_above_threshold, Order, order_containers) {
    small_multimap<Order, 4> map;
    for (int i = 0; i < 40; ++i) {
        map.emplace_back("k" + std::to_string(i % 7), i);
        for (int key = 0; key < 7; ++key) {
            auto const name = "k" + std::to_string(key);
            auto const expected = static_cast<std::size_t>(
                std::ranges::count(map, name, [](auto const& entry) { return entry.first; }));
            BOOST_TEST(map.count(name) == expected);
            BOOST_TEST(map.contains(name) == (expected != 0));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(key_iterators_convert_explicitly_to_positional_iterators, Order,
                              order_containers) {
    using map_type = small_multimap<Order, 4>;
    static_assert(
        std::is_constructible_v<typename map_type::iterator, typename map_type::key_iterator>);
    static_assert(std::is_constructible_v<typename map_type::const_iterator,
                                          typename map_type::const_key_iterator>);
    static_assert(
        !std::is_convertible_v<typename map_type::key_iterator, typename map_type::iterator>);
    static_assert(!std::is_constructible_v<typename map_type::iterator,
                                           typename map_type::const_key_iterator>);

    map_type map;
    for (int size = 1; size <= 10; ++size) {
        map.emplace(map.begin() + size / 2, size % 3 == 0 ? "x" : "y", size);
        auto const& const_map = map;
        for (auto it = map.equal_range("x").begin(); it != map.equal_range("x").end(); ++it) {
            typename map_type::iterator const position(it);
            BOOST_TEST(&*position == &*it);
            BOOST_TEST(&map[static_cast<std::size_t>(position - map.begin())] == &*it);
        }
        for (auto it = const_map.equal_range("y").begin(); it != const_map.equal_range("y").end();
             ++it) {
            BOOST_TEST(&*typename map_type::const_iterator(it) == &*it);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(
    converted_key_iterators_support_positional_arithmetic_with_and_without_index, Order,
    order_containers) {
    for (int const size : {3, 12}) {
        auto map = numbered<small_multimap<Order, 4>>(size);
        map.emplace_back("1", 100);
        auto const matches = map.equal_range("1");
        for (auto it = matches.begin(); it != matches.end(); ++it) {
            typename small_multimap<Order, 4>::iterator const position(it);
            auto const index = position - map.begin();
            BOOST_TEST(&map[static_cast<std::size_t>(index)] == &*it);
            BOOST_TEST((map.begin() + index == position));
            BOOST_TEST((position + 1 - 1 == position));
            BOOST_TEST((position < map.end()));
            BOOST_TEST((std::next(position) == map.begin() + index + 1));
        }
        BOOST_TEST((map.find("1") == map.begin() + 1 || map.find("1") == std::prev(map.end())));
        BOOST_TEST((map.find_nth("1", -1) == std::prev(map.end())));
        BOOST_TEST((map.find("missing") == map.end()));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_nth_follows_sequence_order_below_and_above_the_threshold, Order,
                              order_containers) {
    small_multimap<Order, 4> map;
    static_assert(std::is_same_v<decltype(map.find_nth("x", 0)),
                                 typename small_multimap<Order, 4>::iterator>);
    static_assert(std::is_same_v<decltype(std::as_const(map).find_nth("x", 0)),
                                 typename small_multimap<Order, 4>::const_iterator>);
    check_find_nth(map, std::string("x"));
    for (int i = 0; i < 24; ++i) {
        auto const position = map.begin() + (i * 7) % (std::ssize(map) + 1);
        map.emplace(position, i % 3 == 0 ? "x" : (i % 3 == 1 ? "y" : "z"), i);
        for (auto const* key : {"x", "y", "z", "missing"}) {
            check_find_nth(map, std::string(key));
        }
    }
    map.rekey(map.begin() + 3, "x");
    map.erase(map.begin() + 5);
    map.erase(map.find_nth("x", -1));
    map.emplace(map.begin(), "x", 99);
    for (auto const* key : {"x", "y", "z"}) {
        check_find_nth(map, std::string(key));
    }
    BOOST_TEST(map.find_nth("x", 0)->second == 99);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_nth_ignores_the_order_of_hash_collisions, Order,
                              order_containers) {
    colliding_multimap<Order> map;
    for (int i = 0; i < 12; ++i) {
        map.emplace(map.begin() + (i % 2 == 0 ? 0 : std::ssize(map)), "k" + std::to_string(i % 3),
                    i);
        for (int key = 0; key < 3; ++key) {
            check_find_nth(map, "k" + std::to_string(key));
        }
    }
    BOOST_TEST(map.find_nth("k0", 0)->second == 6);
    BOOST_TEST(map.find_nth("k0", -1)->second == 9);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(has_duplicate_keys_is_false_when_all_keys_differ, Order,
                              order_containers) {
    small_multimap<Order, 0> indexed;
    multimap<Order> plain;
    BOOST_TEST(!indexed.has_duplicate_keys());
    BOOST_TEST(!plain.has_duplicate_keys());
    indexed.emplace_back("a", 1);
    plain.emplace_back("a", 1);
    BOOST_TEST(!indexed.has_duplicate_keys());
    BOOST_TEST(!plain.has_duplicate_keys());
    for (int i = 0; i < 40; ++i) {
        indexed.emplace_back("k" + std::to_string(i), i);
        plain.emplace_back("k" + std::to_string(i), i);
        BOOST_TEST(!indexed.has_duplicate_keys());
        BOOST_TEST(!plain.has_duplicate_keys());
    }
    map<Order> unique;
    unique.emplace_back("a", 1);
    unique.emplace_back("b", 2);
    BOOST_TEST(!unique.has_duplicate_keys());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(has_duplicate_keys_is_true_when_two_keys_are_equal, Order,
                              order_containers) {
    small_multimap<Order, 0> indexed;
    multimap<Order> plain;
    multimap<Order> large;
    for (int i = 0; i < 40; ++i) {
        large.emplace_back("k" + std::to_string(i), i);
    }
    for (auto* map : {&plain, &large}) {
        map->emplace(map->begin() + std::ssize(*map) / 2, "x", 1);
        map->emplace_back("x", 2);
        BOOST_TEST(map->has_duplicate_keys());
    }
    indexed.emplace_back("x", 1);
    indexed.emplace_back("y", 2);
    indexed.emplace_back("x", 3);
    BOOST_TEST(indexed.has_duplicate_keys());

    for (auto* map : {&plain, &large}) {
        map->erase(map->find("x"));
        BOOST_TEST(!map->has_duplicate_keys());
        map->emplace(map->begin(), "x", 3);
        BOOST_TEST(map->has_duplicate_keys());
    }
    indexed.erase(indexed.find("x"));
    BOOST_TEST(!indexed.has_duplicate_keys());
    indexed.emplace(indexed.begin(), "x", 4);
    BOOST_TEST(indexed.has_duplicate_keys());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(has_duplicate_keys_ignores_hash_collisions, Order,
                              order_containers) {
    colliding_multimap<Order> map;
    for (int i = 0; i < 8; ++i) {
        map.emplace_back("k" + std::to_string(i), i);
    }
    BOOST_TEST(!map.has_duplicate_keys());
    map.emplace_back("k3", 8);
    BOOST_TEST(map.has_duplicate_keys());
}

struct length_hash {
    std::size_t operator()(std::string const& key) const noexcept { return key.size(); }
};

template <class Order>
using indexed_length_multimap =
    typename Order::template multimap<std::string, int, length_hash, std::equal_to<std::string>,
                                      std::allocator<std::pair<std::string const, int>>, 0>;

BOOST_AUTO_TEST_CASE_TEMPLATE(has_duplicate_keys_ignores_hash_collisions_in_the_index, Order,
                              order_containers) {
    indexed_length_multimap<Order> map;
    for (auto const* key : {"a", "bb", "cc", "dd", "eee", "fff"}) {
        map.emplace_back(key, 0);
    }
    BOOST_TEST(!map.has_duplicate_keys());
    map.emplace(map.begin(), "cc", 1);
    BOOST_TEST(map.has_duplicate_keys());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(has_duplicate_keys_allocates_nothing, Order, order_containers) {
    bq::test::counting_resource resource;
    pmr_multimap<Order> map(&resource);
    for (int i = 0; i < 10; ++i) {
        map.emplace_back(std::pmr::string("k" + std::to_string(i % 7), &resource), "v");
    }
    auto const allocations = resource.allocations.size();
    BOOST_TEST(map.has_duplicate_keys());
    BOOST_TEST(resource.allocations.size() == allocations);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_nth_returns_end_on_an_empty_container, Order, order_containers) {
    small_multimap<Order, 0> indexed;
    multimap<Order> plain;
    for (std::ptrdiff_t index : {std::numeric_limits<std::ptrdiff_t>::min(), std::ptrdiff_t{-1},
                                 std::ptrdiff_t{0}, std::numeric_limits<std::ptrdiff_t>::max()}) {
        BOOST_TEST((indexed.find_nth("a", index) == indexed.end()));
        BOOST_TEST((std::as_const(plain).find_nth("a", index) == plain.cend()));
    }
    indexed.emplace_back("a", 1);
    indexed.clear();
    BOOST_TEST((indexed.find_nth("a", 0) == indexed.end()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_nth_accepts_heterogeneous_keys, Order, order_containers) {
    transparent_multimap<Order> map;
    for (int i = 0; i < 10; ++i) {
        map.emplace_back(std::to_string(i % 4), i);
    }
    std::string_view const key = "2";
    check_find_nth(map, key);
    BOOST_TEST(map.find_nth(key, 1)->second == 6);
    BOOST_TEST(std::as_const(map).find_nth(key, -2)->second == 2);
    BOOST_TEST((map.find_nth(std::string_view("9"), 0) == map.end()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_nth_on_unique_keys_has_one_occurrence, Order, order_containers) {
    typename Order::template map<std::string, int, std::hash<std::string>,
                                 std::equal_to<std::string>,
                                 std::allocator<std::pair<std::string const, int>>, 2>
        map;
    for (int i = 0; i < 6; ++i) {
        map.emplace(map.begin(), std::to_string(i), i);
        check_find_nth(map, std::to_string(i));
        check_find_nth(map, std::to_string(i / 2));
    }
    BOOST_TEST((map.find_nth("3", 0) == map.find("3")));
    BOOST_TEST((map.find_nth("3", -1) == map.find("3")));
    BOOST_TEST((map.find_nth("3", 1) == map.end()));
    BOOST_TEST((map.find_nth("3", -2) == map.end()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lookup_works_from_the_first_insert_when_threshold_is_zero, Order,
                              order_containers) {
    small_multimap<Order, 0> map;
    map.emplace_back("a", 1);
    BOOST_TEST(map.find("a")->second == 1);
    map.clear();
    BOOST_TEST((map.find("a") == map.end()));
    map.emplace_back("a", 2);
    BOOST_TEST(map.find("a")->second == 2);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(equal_keys_above_the_threshold_build_no_index, Order,
                              order_containers) {
    failing_resource resource;
    auto map = reserved<probed_multimap<Order>>(resource);
    for (int i = 0; i < 40; ++i) {
        append(map, "_");
        BOOST_TEST(!indexed(map, resource));
    }
    check_lookups(map);
    BOOST_TEST(!indexed(map, resource));
    append(map, "a");
    BOOST_TEST(indexed(map, resource));
    check_lookups(map);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(mixed_keys_up_to_the_threshold_build_the_index_past_it, Order,
                              order_containers) {
    failing_resource resource;
    auto map = reserved<probed_multimap<Order>>(resource);
    append(map, "aaba");
    BOOST_TEST(!indexed(map, resource));
    append(map, "a");
    BOOST_TEST(indexed(map, resource));
    check_lookups(map);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(growth_past_the_threshold_after_erase_scans_again, Order,
                              order_containers) {
    failing_resource resource;
    auto map = reserved<probed_multimap<Order>>(resource);
    append(map, "__________");
    map.erase(map.begin() + 3, map.end());
    append(map, "a");
    BOOST_TEST(!indexed(map, resource));
    append(map, "_");
    BOOST_TEST(indexed(map, resource));
    check_lookups(map);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(insert_at_the_front_compares_with_another_element, Order,
                              order_containers) {
    failing_resource resource;
    auto map = reserved<probed_multimap<Order>>(resource);
    append(map, "__________");
    map.emplace(map.begin(), "", -1);
    BOOST_TEST(!indexed(map, resource));
    map.emplace(map.begin(), "a", -2);
    BOOST_TEST(indexed(map, resource));
    BOOST_TEST(map.find("a")->second == -2);
    check_lookups(map);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(copy_builds_the_index_only_for_different_hashes, Order,
                              order_containers) {
    failing_resource resource;
    auto equal = reserved<probed_multimap<Order>>(resource);
    append(equal, "__________");
    auto mixed = reserved<probed_multimap<Order>>(resource);
    append(mixed, "aaba______");

    failing_resource equal_copy_resource;
    probed_multimap<Order> equal_copy(equal, &equal_copy_resource);
    BOOST_TEST(!indexed(equal_copy, equal_copy_resource));
    BOOST_TEST((equal_copy == equal));
    check_lookups(equal_copy);

    failing_resource mixed_copy_resource;
    probed_multimap<Order> mixed_copy(mixed, &mixed_copy_resource);
    BOOST_TEST(indexed(mixed_copy, mixed_copy_resource));
    BOOST_TEST((mixed_copy == mixed));
    check_lookups(mixed_copy);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rekey_to_a_different_hash_builds_the_index, Order, order_containers) {
    for (std::size_t position : {0u, 3u, 9u}) {
        failing_resource resource;
        auto map = reserved<probed_multimap<Order>>(resource);
        append(map, "__________");
        map.rekey(map.begin() + position, "");
        BOOST_TEST(!indexed(map, resource));
        map.rekey(map.begin() + position, "a");
        BOOST_TEST(indexed(map, resource));
        BOOST_TEST((map.find("a") == map.begin() + position));
        check_lookups(map);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_index_build_in_rekey_leaves_container_unchanged, Order,
                              order_containers) {
    for (std::size_t fail = 0;; ++fail) {
        failing_resource resource;
        auto map = reserved<probed_multimap<Order>>(resource);
        append(map, "__________");
        auto const before = contents(map);
        auto const live = resource.live;
        resource.fail_at = resource.allocations + fail;
        try {
            map.rekey(map.begin() + 3, "a");
        } catch (std::bad_alloc const&) {
            BOOST_TEST((contents(map) == before));
            BOOST_TEST(resource.live == live);
            BOOST_TEST(!map.contains("a"));
            BOOST_TEST(map.count("") == 10u);
            continue;
        }
        BOOST_TEST(fail == 2u);
        BOOST_TEST(indexed(map, resource));
        BOOST_TEST(map.find("a")->second == 3);
        break;
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lookups_agree_with_and_without_the_index, Order, order_containers) {
    failing_resource plain_resource;
    auto plain = reserved<probed_multimap<Order>>(plain_resource);
    append(plain, "______________________________");
    failing_resource indexed_resource;
    auto with_index = reserved<probed_multimap<Order>>(indexed_resource);
    append(with_index, "______________________________");
    with_index.rekey(with_index.end() - 1, "a");
    with_index.rekey(with_index.end() - 1, "");
    BOOST_TEST(!indexed(plain, plain_resource));
    BOOST_TEST(indexed(with_index, indexed_resource));
    BOOST_TEST((plain == with_index));
    check_lookups(plain);
    check_lookups(with_index);
    for (std::ptrdiff_t n = -31; n <= 30; ++n) {
        BOOST_TEST((plain.find_nth("", n) - plain.begin() ==
                    with_index.find_nth("", n) - with_index.begin()));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(hash_collisions_do_not_mix_keys, Order, order_containers) {
    colliding_multimap<Order> map;
    for (int i = 0; i < 20; ++i) {
        map.emplace_back("k" + std::to_string(i % 5), i);
    }
    BOOST_TEST((values_for(map, "k2") == std::vector<int>{2, 7, 12, 17}));
    BOOST_TEST(map.erase("k2") == 4u);
    BOOST_TEST(map.count("k3") == 4u);
    BOOST_TEST(map.size() == 16u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(erase_by_key_keeps_order_of_the_rest, Order, order_containers) {
    for (int count : {6, 30}) {
        auto map = numbered<multimap<Order>>(count);
        map.emplace(map.begin() + 2, "4", 100);
        map.emplace_back("4", 200);
        BOOST_TEST(map.erase("4") == 3u);
        BOOST_TEST(map.erase("4") == 0u);
        std::vector<std::pair<std::string, int>> expected;
        for (int i = 0; i < count; ++i) {
            if (i != 4) {
                expected.emplace_back(std::to_string(i), i);
            }
        }
        BOOST_TEST((contents(map) == expected));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(range_erase_and_pop_back, Order, order_containers) {
    auto map = numbered<multimap<Order>>(20);
    auto next = map.erase(map.begin() + 2, map.begin() + 18);
    BOOST_TEST(next->first == "18");
    map.pop_back();
    BOOST_TEST((contents(map) ==
                std::vector<std::pair<std::string, int>>{{"0", 0}, {"1", 1}, {"18", 18}}));
    BOOST_TEST((map.find("5") == map.end()));
    BOOST_TEST(map.find("18")->second == 18);
    BOOST_TEST((map.erase(map.begin(), map.begin()) == map.begin()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(range_insert_goes_to_position, Order, order_containers) {
    auto map = numbered<multimap<Order>>(3);
    std::vector<std::pair<std::string, int>> extra{{"a", 10}, {"b", 11}};
    auto first = map.insert(map.begin() + 1, extra.begin(), extra.end());
    BOOST_TEST(first->first == "a");
    BOOST_TEST((contents(map) == std::vector<std::pair<std::string, int>>{
                                     {"0", 0}, {"a", 10}, {"b", 11}, {"1", 1}, {"2", 2}}));
    BOOST_TEST(map.find("b")->second == 11);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rekey_keeps_the_element_in_place, Order, order_containers) {
    for (int count : {5, 40}) {
        auto map = numbered<multimap<Order>>(count);
        auto& third = map[3];
        auto const position = map.begin() + 3;
        map.rekey(position, "1");
        BOOST_TEST(&*position == &third);
        BOOST_TEST((position - map.begin() == 3));
        BOOST_TEST(&map[3] == &third);
        BOOST_TEST(third.first == "1");
        BOOST_TEST(third.second == 3);
        BOOST_TEST(map.count("1") == 2u);
        BOOST_TEST(!map.contains("3"));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ordered_map_rejects_duplicate_keys, Order, order_containers) {
    map<Order> unique;
    auto [first, inserted] = unique.emplace_back("a", 1);
    BOOST_TEST(inserted);
    auto [again, inserted_again] = unique.emplace(unique.begin(), "a", 2);
    BOOST_TEST(!inserted_again);
    BOOST_TEST((again == first));
    BOOST_TEST(again->second == 1);
    BOOST_TEST(!unique.push_back({"a", 3}).second);
    BOOST_TEST(unique.insert(unique.begin(), {"b", 2}).second);
    BOOST_TEST(unique.front().first == "b");

    BOOST_TEST(!unique.rekey(unique.begin(), "a"));
    BOOST_TEST(unique.front().first == "b");
    BOOST_TEST(unique.rekey(unique.begin(), "b"));
    BOOST_TEST(unique.rekey(unique.begin(), "c"));
    BOOST_TEST(unique.front().first == "c");

    map<Order> from_list{{"x", 1}, {"y", 2}, {"x", 3}};
    BOOST_TEST(
        (contents(from_list) == std::vector<std::pair<std::string, int>>{{"x", 1}, {"y", 2}}));
    BOOST_TEST(from_list[0].second == 1);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(try_emplace_leaves_arguments_alone_when_key_exists, Order,
                              order_containers) {
    typename Order::template map<std::string, std::unique_ptr<int>> unique;
    auto value = std::make_unique<int>(1);
    BOOST_TEST(unique.try_emplace(unique.end(), "a", std::move(value)).second);
    value = std::make_unique<int>(2);
    BOOST_TEST(!unique.try_emplace(unique.end(), "a", std::move(value)).second);
    BOOST_TEST(value != nullptr);
    BOOST_TEST(*unique.find("a")->second == 1);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(heterogeneous_lookup_with_transparent_functors, Order,
                              order_containers) {
    transparent_multimap<Order> map;
    for (int i = 0; i < 10; ++i) {
        map.emplace_back(std::to_string(i % 4), i);
    }
    std::string_view const key = "2";
    BOOST_TEST(map.find(key)->first == "2");
    BOOST_TEST(map.count(key) == 2u);
    BOOST_TEST(map.contains(key));
    BOOST_TEST(std::ranges::distance(map.equal_range(key)) == 2);
    BOOST_TEST(map.erase(key) == 2u);
    BOOST_TEST(!map.contains("2"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(randomized_operations_match_a_vector_model, Order, order_containers) {
    std::mt19937 rng(12345);
    small_multimap<Order, 8> map;
    std::vector<std::pair<std::string, int>> model;
    for (int step = 0; step < 4000; ++step) {
        auto const key = "k" + std::to_string(rng() % 23);
        auto const pos = model.empty() ? 0 : rng() % (model.size() + 1);
        switch (rng() % 6) {
        case 0:
        case 1:
            map.emplace(map.begin() + static_cast<std::ptrdiff_t>(pos), key, step);
            model.emplace(model.begin() + static_cast<std::ptrdiff_t>(pos), key, step);
            break;
        case 2:
            if (!model.empty()) {
                auto const at = pos % model.size();
                map.erase(map.begin() + static_cast<std::ptrdiff_t>(at));
                model.erase(model.begin() + static_cast<std::ptrdiff_t>(at));
            }
            break;
        case 3:
            BOOST_TEST(map.erase(key) ==
                       static_cast<std::size_t>(
                           std::erase_if(model, [&](auto const& e) { return e.first == key; })));
            break;
        case 4:
            if (!model.empty()) {
                auto const at = pos % model.size();
                map.rekey(map.begin() + static_cast<std::ptrdiff_t>(at), key);
                model[at] = {key, model[at].second};
            }
            break;
        default:
            if (rng() % 50 == 0) {
                map.clear();
                model.clear();
            }
            break;
        }
        BOOST_TEST_REQUIRE(map.size() == model.size());
        auto const expected = static_cast<std::size_t>(
            std::ranges::count(model, key, [](auto const& e) { return e.first; }));
        BOOST_TEST_REQUIRE(map.count(key) == expected);
    }
    BOOST_TEST((contents(map) == model));
    auto copy = map;
    BOOST_TEST((copy == map));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(copy_is_deep_and_moves_steal, Order, order_containers) {
    auto original = numbered<multimap<Order>>(30);
    auto copy = original;
    BOOST_TEST((copy == original));
    copy[0].second = 100;
    BOOST_TEST((copy != original));
    BOOST_TEST(copy.find("29")->second == 29);

    auto const* first = &original[0];
    multimap<Order> moved(std::move(original));
    BOOST_TEST(&moved[0] == first);
    BOOST_TEST(original.empty());
    original.emplace_back("again", 1);
    BOOST_TEST(original.size() == 1u);

    copy = moved;
    BOOST_TEST((copy == moved));
    copy = std::move(moved);
    BOOST_TEST(&copy[0] == first);
    copy = {{"a", 1}};
    BOOST_TEST(copy.size() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(swap_exchanges_contents, Order, order_containers) {
    auto a = numbered<multimap<Order>>(3);
    auto b = numbered<multimap<Order>>(20);
    auto const* a_first = &a[0];
    swap(a, b);
    BOOST_TEST(a.size() == 20u);
    BOOST_TEST(&b[0] == a_first);
    BOOST_TEST((std::prev(b.end())->first == "2"));
    BOOST_TEST(a.find("19")->second == 19);
    multimap<Order> empty;
    swap(empty, b);
    BOOST_TEST(b.empty());
    BOOST_TEST(empty.size() == 3u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(positional_iterators_survive_move_and_swap_with_and_without_index,
                              Order, heap_order_containers) {
    for (int const size : {3, 12}) {
        small_multimap<Order, 4> map;
        for (int i = 0; i < size; ++i) {
            map.emplace_back("k" + std::to_string(i % 3), i);
        }
        auto const matches = static_cast<std::ptrdiff_t>(map.count("k1"));
        typename small_multimap<Order, 4>::iterator const kept(map.equal_range("k1").begin());
        auto const* element = &*kept;
        auto const index = kept - map.begin();

        small_multimap<Order, 4> moved(std::move(map));
        BOOST_TEST(&*kept == element);
        BOOST_TEST(std::ranges::distance(moved.equal_range("k1")) == matches);

        small_multimap<Order, 4> assigned;
        assigned = std::move(moved);
        BOOST_TEST(&*kept == element);
        BOOST_TEST(std::ranges::distance(assigned.equal_range("k1")) == matches);

        small_multimap<Order, 4> swapped;
        swap(swapped, assigned);
        BOOST_TEST(&*kept == element);
        BOOST_TEST((kept - swapped.begin() == index));
        BOOST_TEST(std::ranges::distance(swapped.equal_range("k1")) == matches);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(move_and_swap_keep_lookup_order_and_references, Order,
                              order_containers) {
    using map_type = small_multimap<Order, 4>;
    for (int const size : {3, 12}) {
        map_type map;
        for (int i = 0; i < size; ++i) {
            map.emplace_back("k" + std::to_string(i % 3), i);
        }
        auto const expected = contents(map);
        auto const* element = &map[1];
        auto const check = [&](map_type& actual) {
            BOOST_TEST((contents(actual) == expected));
            BOOST_TEST(&actual[1] == element);
            BOOST_TEST(actual.count("k1") == static_cast<std::size_t>((size + 1) / 3));
            BOOST_TEST(&*actual.find_nth("k1", 0) == element);
            BOOST_TEST(
                (typename map_type::iterator(actual.find_nth("k1", 0)) - actual.begin() == 1));
            BOOST_TEST((actual.find_nth("k0", -1)->second == (size - 1) / 3 * 3));
            actual.erase(actual.begin());
            actual.emplace(actual.begin(), "k0", 0);
            BOOST_TEST((contents(actual) == expected));
        };

        map_type moved(std::move(map));
        check(moved);

        map_type assigned;
        assigned.emplace_back("old", -1);
        assigned = std::move(moved);
        check(assigned);

        map_type swapped;
        swapped.emplace_back("other", -1);
        swap(swapped, assigned);
        check(swapped);
        BOOST_TEST(assigned.size() == 1u);
        BOOST_TEST(assigned.find("other")->second == -1);
        BOOST_TEST((assigned.begin()->first == "other"));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(capacity_follows_the_order_container, Order, order_containers) {
    using bare_order = typename Order::template container<void*, std::allocator<void*>>;
    bare_order bare{typename bare_order::allocator_type()};
    multimap<Order> map;
    bare.reserve(10);
    map.reserve(10);
    BOOST_TEST(map.capacity() >= 10u);
    BOOST_TEST(map.capacity() == bare.capacity());
    BOOST_TEST(map.empty());
    bare.insert(bare.end(), nullptr);
    map.emplace_back("a", 1);
    auto const* first = &map[0];
    bare.shrink_to_fit();
    map.shrink_to_fit();
    BOOST_TEST(map.capacity() == bare.capacity());
    BOOST_TEST(&map[0] == first);
    bare.clear();
    map.clear();
    bare.shrink_to_fit();
    map.shrink_to_fit();
    BOOST_TEST(map.capacity() == bare.capacity());
    BOOST_TEST((map.begin() == map.end()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(memory_resource_reaches_keys_and_values, Order, order_containers) {
    bq::test::counting_resource arena;
    pmr_multimap<Order> map(&arena);
    for (int i = 0; i < 10; ++i) {
        map.emplace_back(bq::test::long_text('k'), bq::test::long_text('v'));
    }
    BOOST_TEST(map.front().first.get_allocator().resource() == &arena);
    BOOST_TEST(map.front().second.get_allocator().resource() == &arena);
    map.rekey(map.begin(), bq::test::long_text('r'));
    BOOST_TEST(map.front().first.get_allocator().resource() == &arena);

    pmr_multimap<Order> plain_copy(map);
    BOOST_TEST(plain_copy.get_allocator().resource() == std::pmr::get_default_resource());

    bq::test::counting_resource other;
    pmr_multimap<Order> copied(map, &other);
    BOOST_TEST(copied.back().second.get_allocator().resource() == &other);
    BOOST_TEST((copied == map));

    auto const* first = &map[0];
    pmr_multimap<Order> stolen(std::move(map), &arena);
    BOOST_TEST(&stolen[0] == first);

    pmr_multimap<Order> moved_across(std::move(stolen), &other);
    BOOST_TEST(moved_across.front().first.get_allocator().resource() == &other);
    BOOST_TEST(
        (moved_across.find(std::pmr::string(bq::test::long_text('k'))) != moved_across.end()));

    stolen = std::move(moved_across);
    BOOST_TEST(stolen.get_allocator().resource() == &arena);
    BOOST_TEST(stolen.front().second.get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(copy_assignment_keeps_destination_resource, Order, order_containers) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_multimap<Order> source(&arena);
    source.emplace_back(bq::test::long_text('k'), bq::test::long_text('v'));

    pmr_multimap<Order> destination(&other);
    destination.emplace_back(bq::test::long_text('x'), bq::test::long_text('y'));
    destination = source;
    BOOST_TEST((destination == source));
    BOOST_TEST(destination.get_allocator().resource() == &other);
    BOOST_TEST(destination.front().first.get_allocator().resource() == &other);
    BOOST_TEST(destination.front().second.get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(move_with_unequal_resource_moves_elements_into_new_nodes, Order,
                              order_containers) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    auto const fill = [](pmr_multimap<Order>& map) {
        for (int i = 0; i < 10; ++i) {
            map.emplace_back(bq::test::long_text('k'), bq::test::long_text('v'));
        }
    };
    auto const check_moved = [&](pmr_multimap<Order> const& target, void const* old_first) {
        BOOST_TEST(target.size() == 10u);
        BOOST_TEST(static_cast<void const*>(&target[0]) != old_first);
        BOOST_TEST(target.get_allocator().resource() == &other);
        BOOST_TEST(target.front().first.get_allocator().resource() == &other);
        BOOST_TEST(target.front().second.get_allocator().resource() == &other);
        BOOST_TEST(target.count(std::pmr::string(bq::test::long_text('k'))) == 10u);
    };
    auto const check_source_usable = [](pmr_multimap<Order>& source) {
        source.emplace_back("again", "value");
        BOOST_TEST(source.find(std::pmr::string("again"))->second == "value");
    };

    pmr_multimap<Order> source(&arena);
    fill(source);
    void const* first = &source[0];
    pmr_multimap<Order> constructed(std::move(source), &other);
    check_moved(constructed, first);
    check_source_usable(source);

    pmr_multimap<Order> assigned_from(&arena);
    fill(assigned_from);
    first = &assigned_from[0];
    pmr_multimap<Order> assigned(&other);
    assigned = std::move(assigned_from);
    check_moved(assigned, first);
    check_source_usable(assigned_from);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(memory_is_released, Order, order_containers) {
    bq::test::counting_resource arena;
    {
        pmr_multimap<Order> map(&arena);
        for (int i = 0; i < 50; ++i) {
            map.emplace_back(std::to_string(i), bq::test::long_text('v'));
        }
        map.erase(map.begin(), map.begin() + 10);
        map.erase("20");
        map.clear();
        for (int i = 0; i < 10; ++i) {
            map.emplace_back(std::to_string(i), "v");
        }
    }
    BOOST_TEST(arena.live() == 0u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_allocation_leaves_container_unchanged, Order,
                              order_containers) {
    using failing_map = typename Order::template multimap<
        std::pmr::string, int, std::hash<std::pmr::string>, std::equal_to<std::pmr::string>,
        std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, int>>, 4>;
    for (int size : {0, 1, 3, 4, 7, 8}) {
        for (std::size_t fail = 0;; ++fail) {
            failing_resource resource;
            bool failed = false;
            {
                failing_map map(&resource);
                for (int i = 0; i < size; ++i) {
                    map.emplace_back(bq::test::long_text(static_cast<char>('a' + i)), i);
                }
                auto const before = contents(map);
                auto const live = resource.live;
                auto const capacity = map.capacity();
                resource.fail_at = resource.allocations + fail;
                try {
                    map.emplace(map.begin(), bq::test::long_text('z'), 99);
                } catch (std::bad_alloc const&) {
                    failed = true;
                    BOOST_TEST((contents(map) == before));
                    auto const capacity_buffers = map.capacity() == capacity ? 0u : 1u;
                    BOOST_TEST(resource.live >= live);
                    BOOST_TEST(resource.live <= live + capacity_buffers);
                    BOOST_TEST(!map.contains(std::pmr::string(bq::test::long_text('z'))));
                    for (auto const& [key, value] : before) {
                        BOOST_TEST(map.find(key)->second == value);
                    }
                }
                if (!failed) {
                    BOOST_TEST(map.size() == static_cast<std::size_t>(size + 1));
                }
            }
            BOOST_TEST(resource.live == 0u);
            if (!failed) {
                break;
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(failed_order_insert_during_copy_releases_everything) {
    using failing_insert_map = order<failing_insert_vector>::multimap<
        std::pmr::string, int, std::hash<std::pmr::string>, std::equal_to<std::pmr::string>,
        std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, int>>, 4>;
    for (std::size_t fail = 0; fail < 6; ++fail) {
        failing_resource resource;
        {
            failing_insert_map original(&resource);
            for (int i = 0; i < 6; ++i) {
                original.emplace_back(bq::test::long_text(static_cast<char>('a' + i)), i);
            }
            auto const live = resource.live;
            failing_insert_vector<bq::detail::ordered::slot,
                                  std::pmr::polymorphic_allocator<bq::detail::ordered::slot>>::
                inserts_before_failure = fail;
            BOOST_CHECK_THROW(failing_insert_map copy(original, &resource), std::bad_alloc);
            failing_insert_vector<bq::detail::ordered::slot,
                                  std::pmr::polymorphic_allocator<bq::detail::ordered::slot>>::
                inserts_before_failure = static_cast<std::size_t>(-1);
            BOOST_TEST(resource.live == live);
        }
        BOOST_TEST(resource.live == 0u);
    }
}

BOOST_AUTO_TEST_CASE(clear_and_destruction_allocate_nothing) {
    using guarded_map = order<constructor_allocating_vector>::multimap<
        std::pmr::string, int, std::hash<std::pmr::string>, std::equal_to<std::pmr::string>,
        std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, int>>, 4>;
    failing_resource resource;
    {
        guarded_map map(&resource);
        for (int i = 0; i < 6; ++i) {
            map.emplace_back(bq::test::long_text(static_cast<char>('a' + i)), i);
        }
        resource.fail_at = resource.allocations;
        map.clear();
        BOOST_TEST(map.empty());
    }
    BOOST_TEST(resource.live == 0u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(throwing_hash_or_value_leaves_container_unchanged, Order,
                              order_containers) {
    for (int size : {2, 10}) {
        throwing_hash_multimap<Order> map;
        for (int i = 0; i < size; ++i) {
            map.emplace_back(std::to_string(i), i);
        }
        auto const before = contents(map);
        BOOST_CHECK_THROW(map.emplace_back(throwing_hash::poison, 1), std::runtime_error);
        BOOST_CHECK_THROW(map.rekey(map.begin(), throwing_hash::poison), std::runtime_error);
        BOOST_CHECK_THROW(map.erase(throwing_hash::poison), std::runtime_error);
        BOOST_TEST((contents(map) == before));
        BOOST_TEST(map.find("0")->second == 0);
    }

    typename Order::template multimap<std::string, throws_on_construction> map;
    map.emplace_back("a", 1);
    BOOST_CHECK_THROW(map.emplace_back("b", -1), std::runtime_error);
    BOOST_TEST(map.size() == 1u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(throwing_element_constructor_leaves_container_unchanged, Order,
                              order_containers) {
    using throwing_map = typename Order::template multimap<
        std::pmr::string, throws_on_construction, std::hash<std::pmr::string>,
        std::equal_to<std::pmr::string>,
        std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, throws_on_construction>>,
        4>;
    for (int size : {0, 1, 3, 4, 7, 8}) {
        failing_resource resource;
        throwing_map map(&resource);
        for (int i = 0; i < size; ++i) {
            map.emplace_back(bq::test::long_text(static_cast<char>('a' + i)), i);
        }
        auto const before = contents(map);
        auto const live = resource.live;
        BOOST_CHECK_THROW(map.emplace(map.begin(), bq::test::long_text('z'), -1),
                          std::runtime_error);
        BOOST_TEST((contents(map) == before));
        BOOST_TEST(resource.live == live);
        for (auto const& [key, value] : before) {
            BOOST_TEST(map.find(key)->second.value == value.value);
        }
    }
}

template <class Map, class Functor>
void check_failed_functor_assignment_empties_destination() {
    for (int size : {2, 10}) {
        Map source;
        for (int i = 0; i < size; ++i) {
            source.emplace_back(std::to_string(i), i);
        }
        auto const before = contents(source);

        Map destination;
        destination.emplace_back("old", 0);
        Functor::fail = true;
        BOOST_CHECK_THROW(destination = source, std::runtime_error);
        Functor::fail = false;
        BOOST_TEST(destination.empty());
        BOOST_TEST((contents(source) == before));
        destination.emplace_back("new", 1);
        BOOST_TEST(destination.find("new")->second == 1);

        Map moved_into;
        moved_into.emplace_back("old", 0);
        Functor::fail = true;
        BOOST_CHECK_THROW(moved_into = std::move(source), std::runtime_error);
        Functor::fail = false;
        BOOST_TEST(moved_into.empty());
        BOOST_TEST((contents(source) == before));
        moved_into.emplace_back("new", 1);
        BOOST_TEST(moved_into.find("new")->second == 1);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(failed_functor_assignment_leaves_destination_empty, Order,
                              order_containers) {
    check_failed_functor_assignment_empties_destination<
        assignment_multimap<Order, throwing_hash_assignment, std::equal_to<std::string>>,
        throwing_hash_assignment>();
    check_failed_functor_assignment_empties_destination<
        assignment_multimap<Order, std::hash<std::string>, throwing_key_eq_assignment>,
        throwing_key_eq_assignment>();
}

BOOST_AUTO_TEST_CASE_TEMPLATE(serves_as_tree_children, Order, order_containers) {
    bq::tree<int, Order::template forest> root(1);
    root.children().emplace_back("a", 2).second.children().emplace_back("b", 3);
    auto copy = root;
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.children().find("a")->second.children().front().second.payload() == 3);
    static_assert(std::is_nothrow_move_constructible_v<bq::tree<int, Order::template forest>>);
}

BOOST_AUTO_TEST_CASE(order_container_growth_policy_applies) {
    bq::ordered_multimap<std::string, int, std::hash<std::string>, std::equal_to<std::string>,
                         std::allocator<std::pair<std::string const, int>>, doubling_vector>
        map;
    std::vector<std::size_t> capacities;
    for (int i = 0; i < 16; ++i) {
        map.emplace_back(std::to_string(i), i);
        if (capacities.empty() || capacities.back() != map.capacity()) {
            capacities.push_back(map.capacity());
        }
    }
    BOOST_TEST(capacities == (std::vector<std::size_t>{1, 2, 4, 8, 16}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_SUITE_END()
