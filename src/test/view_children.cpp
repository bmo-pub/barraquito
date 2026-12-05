#include <bq/view_children.hpp>

#include <bq/flexarray.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using node = bq::tree<bq::flexarray_view<std::byte const>, bq::view_children>;
using children = bq::view_children<node>;
using access = bq::detail::view::children_access<node>;

class level {
public:
    explicit level(std::vector<std::string> keys) : keys_(std::move(keys)) {
        auto* const data = static_cast<children::value_type*>(
            arena_.allocate(access::bytes(keys_.size()), alignof(children::value_type)));
        for (std::size_t i = 0; i < keys_.size(); ++i) {
            std::construct_at(data + i, keys_[i], node{});
        }
        children_ = access::close(data, keys_.size());
    }

    children const& get() const noexcept { return children_; }

private:
    std::vector<std::string> keys_;
    std::pmr::monotonic_buffer_resource arena_;
    children children_;
};

using reference = bq::ordered_multimap<std::string, int>;

std::vector<std::string> numbered(std::size_t size) {
    std::vector<std::string> keys;
    for (std::size_t i = 0; i < size; ++i) {
        keys.push_back("k" + std::to_string(i));
    }
    return keys;
}

template <class Range, class It>
std::ptrdiff_t position(Range const& range, It it) {
    return it == std::ranges::end(range) ? -1 : std::distance(std::ranges::begin(range), it);
}

// ordered_multimap's `find` and `equal_range` may pick any order among repeated Keys; the view's
// follow sequence order, so `find_nth(key, 0)` and sorted positions are the reference.
bool agrees_on(level const& level, reference const& expected, std::string const& key) {
    auto const& c = level.get();
    bool agrees = position(c, c.find(key)) == position(expected, expected.find_nth(key, 0)) &&
                  c.count(key) == expected.count(key) && c.contains(key) == expected.contains(key);
    auto const n = static_cast<std::ptrdiff_t>(expected.count(key));
    for (auto i = -n - 2; i <= n + 1; ++i) {
        if (position(c, c.find_nth(key, i)) != position(expected, expected.find_nth(key, i))) {
            BOOST_TEST_MESSAGE("find_nth(\"" << key << "\", " << i << ") disagrees");
            agrees = false;
        }
    }
    std::vector<std::ptrdiff_t> expected_range;
    auto const expected_matches = expected.equal_range(key);
    for (auto it = expected_matches.begin(); it != expected_matches.end(); ++it) {
        expected_range.push_back(position(expected, reference::const_iterator(it)));
    }
    std::ranges::sort(expected_range);
    std::vector<std::ptrdiff_t> range;
    auto const matches = c.equal_range(key);
    for (auto it = matches.begin(); it != matches.end(); ++it) {
        auto const at = static_cast<children::iterator>(it);
        if (&*it != at || it->first != key) {
            agrees = false;
        }
        range.push_back(position(c, at));
    }
    if (range != expected_range) {
        BOOST_TEST_MESSAGE("equal_range(\"" << key << "\") disagrees");
        agrees = false;
    }
    if (!agrees) {
        BOOST_TEST_MESSAGE("lookups of \"" << key << "\" disagree");
    }
    return agrees;
}

bool agrees_with_multimap(std::vector<std::string> const& keys) {
    level const level(keys);
    reference expected;
    for (auto const& key : keys) {
        expected.emplace_back(key, 0);
    }
    auto const& c = level.get();
    if (c.size() != keys.size() || c.empty() != keys.empty()) {
        return false;
    }
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (c[i].first != keys[i] || &c[i] != c.data() + i || &c[i] != c.begin() + i) {
            return false;
        }
    }
    if (!keys.empty() && (&c.front() != c.begin() || &c.back() != c.end() - 1)) {
        return false;
    }
    auto probes = keys;
    probes.push_back("missing");
    probes.push_back("");
    return std::ranges::all_of(probes,
                               [&](auto const& key) { return agrees_on(level, expected, key); });
}

std::vector<std::string> with_repeats(std::size_t size, std::size_t first, std::size_t repeats) {
    auto keys = numbered(size);
    for (std::size_t i = first; i < first + repeats; ++i) {
        keys[i] = "repeated";
    }
    return keys;
}

template <class Operation>
bool takes_under_10_ms(char const* name, Operation operation) {
    auto const start = std::chrono::steady_clock::now();
    bool const correct = operation();
    auto const elapsed = std::chrono::steady_clock::now() - start;
    using milliseconds = std::chrono::duration<double, std::milli>;
    BOOST_TEST_MESSAGE(name << ": " << milliseconds(elapsed).count() << " ms");
    return correct && elapsed < std::chrono::milliseconds(10);
}

static_assert(std::forward_iterator<children::key_iterator>);
static_assert(std::same_as<children::const_key_iterator, children::key_iterator>);
static_assert(std::same_as<decltype(std::declval<children const&>().equal_range("")),
                           std::ranges::subrange<children::key_iterator>>);
static_assert(std::is_constructible_v<children::iterator, children::key_iterator>);
static_assert(!std::is_convertible_v<children::key_iterator, children::iterator>);
static_assert(std::same_as<children::iterator, children::const_iterator>);
static_assert(std::same_as<children::iterator, children::value_type const*>);
static_assert(std::is_trivially_destructible_v<node>);
static_assert(sizeof(void*) != 8 || sizeof(children::value_type) == 48);
template <class Children>
concept mutable_children =
    requires(Children c) { c.emplace_back("", node{}); } || requires(Children c) {
        c.erase(c.begin());
    } || requires(Children c) { c.clear(); } || requires(Children c) { c.reserve(1); };
static_assert(!mutable_children<children>);
static_assert(mutable_children<bq::ordered_multimap<std::string, node>>);
static_assert(
    std::same_as<decltype(*std::declval<children&>().begin()), children::value_type const&>);

} // namespace

BOOST_AUTO_TEST_SUITE(view_children)

BOOST_AUTO_TEST_CASE(an_empty_level_has_no_entries) {
    level const empty({});
    auto const& c = empty.get();
    BOOST_TEST(c.size() == 0u);
    BOOST_TEST(c.empty());
    BOOST_TEST((c.begin() == c.end()));
    BOOST_TEST((c.find("") == c.end()));
    BOOST_TEST(!c.contains(""));
    BOOST_TEST(c.count("") == 0u);
}

BOOST_AUTO_TEST_CASE(levels_with_unique_keys_agree_with_ordered_multimap) {
    for (std::size_t size : {0u, 1u, 16u, 17u, 100u}) {
        BOOST_TEST_CONTEXT("size " << size) {
            BOOST_TEST(agrees_with_multimap(numbered(size)));
        }
    }
}

BOOST_AUTO_TEST_CASE(repeated_keys_agree_with_ordered_multimap) {
    for (std::size_t size : {16u, 17u, 100u}) {
        BOOST_TEST_CONTEXT("size " << size) {
            BOOST_TEST(agrees_with_multimap(with_repeats(size, 0, 3)));
            BOOST_TEST(agrees_with_multimap(with_repeats(size, size / 2 - 1, 3)));
            BOOST_TEST(agrees_with_multimap(with_repeats(size, size - 3, 3)));
            auto spread = numbered(size);
            spread.front() = spread[size / 2] = spread.back() = "repeated";
            BOOST_TEST(agrees_with_multimap(spread));
            BOOST_TEST(agrees_with_multimap(std::vector<std::string>(size, "")));
        }
    }
}

BOOST_AUTO_TEST_CASE(unique_keys_of_a_large_level_are_found_without_a_scan) {
    constexpr std::size_t size = 64 * 1024;
    auto const keys = numbered(size);
    level const large(keys);
    auto const& c = large.get();
    auto const start = std::chrono::steady_clock::now();
    std::size_t found = 0;
    for (std::size_t i = 0; i < size; ++i) {
        auto const& key = keys[i];
        auto const range = c.equal_range(key);
        found += c.find(key) == c.begin() + i && c.count(key) == 1 &&
                 c.find_nth(key, 0) == c.begin() + i && c.find_nth(key, -1) == c.begin() + i &&
                 c.find_nth(key, 1) == c.end() && c.find_nth(key, -2) == c.end() &&
                 std::ranges::next(range.begin()) == range.end();
    }
    auto const elapsed = std::chrono::steady_clock::now() - start;
    BOOST_TEST(found == size);
    BOOST_TEST(elapsed < std::chrono::milliseconds(500));
}

BOOST_AUTO_TEST_CASE(each_operation_on_a_sequence_of_64_ki_entries_takes_under_10_ms) {
    constexpr std::size_t size = 64 * 1024;
    std::pmr::monotonic_buffer_resource arena;
    auto* const data = static_cast<children::value_type*>(
        arena.allocate(access::bytes(size), alignof(children::value_type)));
    for (std::size_t i = 0; i < size; ++i) {
        std::construct_at(data + i, std::string_view(), node{});
    }
    children sequence;
    BOOST_TEST(takes_under_10_ms("close", [&] {
        sequence = access::close(data, size);
        return sequence.size() == size;
    }));
    BOOST_TEST(takes_under_10_ms("find", [&] { return sequence.find("") == sequence.begin(); }));
    BOOST_TEST(takes_under_10_ms("find missing", [&] { return !sequence.contains("x"); }));
    BOOST_TEST(takes_under_10_ms("count", [&] { return sequence.count("") == size; }));
    BOOST_TEST(takes_under_10_ms("find_nth", [&] {
        return sequence.find_nth("", size / 2) == sequence.begin() + size / 2;
    }));
    BOOST_TEST(takes_under_10_ms("find_nth negative", [&] {
        return sequence.find_nth("", -1) == sequence.end() - 1 &&
               sequence.find_nth("", -static_cast<std::ptrdiff_t>(size)) == sequence.begin();
    }));
    BOOST_TEST(takes_under_10_ms("equal_range", [&] {
        return std::ranges::distance(sequence.equal_range("")) == static_cast<std::ptrdiff_t>(size);
    }));
}

BOOST_AUTO_TEST_CASE(levels_compare_by_their_entries_in_sequence_order) {
    level const a({"a", "b"});
    level const same({"a", "b"});
    level const reversed({"b", "a"});
    BOOST_TEST((a.get() == same.get()));
    BOOST_TEST((a.get() != reversed.get()));
    BOOST_TEST((node({}, a.get()) == node({}, same.get())));
}

BOOST_AUTO_TEST_SUITE_END()
