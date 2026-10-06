#include <bq/assoc_tree.hpp>
#include <bq/tree.hpp>

#include <boost/container/flat_map.hpp>
#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace {

using list_tree = bq::tree<int>;

list_tree make_list_sample() {
    return list_tree(0, {list_tree(1), list_tree(2, {list_tree(21), list_tree(22)}), list_tree(3)});
}

template <class T>
using string_map = std::map<std::string, T>;

using map_tree = bq::tree<int, string_map>;

map_tree make_map_sample() {
    map_tree root(0);
    auto& net = root.children()["net"];
    net.payload() = 1;
    net.children()["timeout"].payload() = 30;
    root.children()["log"].payload() = 2;
    return root;
}

template <class T>
using flat_string_multimap = boost::container::flat_multimap<std::string, T>;

using flat_tree = bq::tree<int, flat_string_multimap>;

flat_tree make_flat_sample() {
    flat_tree root(0);
    root.children().emplace("item", 10);
    root.children().emplace("log", 2);
    root.children().emplace("item", 11);
    root.children().emplace("item", 12);
    root.children().emplace("net", 1)->second.children().emplace("timeout", 30);
    return root;
}

using config_tree = bq::assoc_tree<int, std::string>;
using indexed_config_tree = bq::assoc_tree<int, std::string, std::hash<std::string>,
                                           std::equal_to<std::string>, std::allocator<void>, 2>;
using config_trees = std::tuple<config_tree, indexed_config_tree>;

template <class Tree = config_tree>
Tree make_config_sample() {
    Tree root(0);
    auto& net = root.children().emplace_back("net", 1).second;
    net.children().emplace_back("timeout", 30);
    root.children().emplace_back("item", 10);
    root.children().emplace_back("log", 2);
    root.children().emplace_back("item", 11);
    root.children().emplace_back("item", 12);
    return root;
}

using namespace std::string_view_literals;

struct string_hash {
    using is_transparent = void;

    std::size_t operator()(std::string_view key) const noexcept {
        return std::hash<std::string_view>{}(key);
    }
};

using transparent_tree = bq::assoc_tree<int, std::string, string_hash, std::equal_to<>>;

static_assert(std::is_same_v<decltype(bq::single("a")), bq::single_segment<char const*>>);
static_assert(std::is_same_v<decltype(bq::any(std::string("a"))), bq::any_segment<std::string>>);
static_assert(std::is_same_v<decltype(bq::nth(std::cref(std::declval<std::string const&>()), 1)),
                             bq::nth_key_segment<std::reference_wrapper<std::string const>>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / bq::single("a") / bq::nth("b", 1)),
                             bq::path<bq::nth_segment, bq::single_segment<char const*>,
                                      bq::nth_key_segment<char const*>>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / (bq::nth(1) / bq::nth(2))),
                             bq::path<bq::nth_segment, bq::nth_segment, bq::nth_segment>>);
static_assert(
    std::is_same_v<decltype((bq::nth(0) / bq::nth(1)) / (bq::nth(2) / bq::nth(3))),
                   bq::path<bq::nth_segment, bq::nth_segment, bq::nth_segment, bq::nth_segment>>);

template <class Lhs, class Rhs>
concept divisible = requires(Lhs const& lhs, Rhs const& rhs) { lhs / rhs; };

static_assert(!divisible<int, bq::nth_segment>);
static_assert(!divisible<bq::nth_segment, char const*>);
static_assert(!divisible<std::string, std::string>);
static_assert(!divisible<std::tuple<int>, bq::nth_segment>);

template <class Tree, class Path>
concept resolvable = requires(Tree& tree, Path const& p) {
    tree.resolve(p);
    tree.resolve(p, nullptr);
};

template <class Tree, class Path>
concept resolvable_with_fallback =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).resolve(p, nullptr); };

static_assert(resolvable_with_fallback<list_tree&, bq::nth_segment>);
static_assert(resolvable_with_fallback<list_tree const&, bq::nth_segment>);
static_assert(!resolvable_with_fallback<list_tree, bq::nth_segment>);
static_assert(!resolvable_with_fallback<list_tree const, bq::nth_segment>);

static_assert(resolvable<list_tree, bq::nth_segment>);
static_assert(!resolvable<list_tree, bq::any_segment<int>>);
static_assert(!resolvable<list_tree, bq::path<bq::nth_segment, bq::single_segment<int>>>);
static_assert(resolvable<map_tree const,
                         bq::path<bq::any_segment<char const*>, bq::single_segment<char const*>>>);
static_assert(!resolvable<map_tree, bq::nth_segment>);
static_assert(!resolvable<map_tree, bq::nth_key_segment<char const*>>);
static_assert(
    resolvable<config_tree const, bq::path<bq::nth_segment, bq::nth_key_segment<char const*>>>);
static_assert(!resolvable<list_tree, int>);
static_assert(resolvable<flat_tree const, bq::nth_key_segment<char const*>>);

template <class... Segments>
concept nameable_path = requires { typename bq::path<Segments...>; };

static_assert(nameable_path<bq::nth_segment>);
static_assert(!nameable_path<>);

template <class Resolve>
bool fails_with(Resolve resolve, std::size_t depth, bq::path_reason reason) {
    try {
        resolve();
    } catch (bq::path_error const& error) {
        return error.depth() == depth && error.reason() == reason;
    }
    return false;
}

static_assert(std::is_base_of_v<std::out_of_range, bq::path_error>);

} // namespace

BOOST_AUTO_TEST_SUITE(navigation)

BOOST_AUTO_TEST_CASE(nth_resolves_a_child_by_position) {
    auto root = make_list_sample();
    BOOST_TEST(root.resolve(bq::nth(1)).payload() == 2);
    BOOST_TEST(&root.resolve(bq::nth(0)) == &root.children()[0]);
}

BOOST_AUTO_TEST_CASE(a_path_resolves_one_segment_per_level) {
    auto root = make_list_sample();
    BOOST_TEST(root.resolve(bq::nth(1) / bq::nth(0)).payload() == 21);
    BOOST_TEST(root.resolve(bq::nth(-2) / bq::nth(-1)).payload() == 22);
}

BOOST_AUTO_TEST_CASE(an_index_outside_the_children_throws_out_of_range_at_its_depth) {
    auto root = make_list_sample();
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::nth(3)); }, 0, bq::path_reason::out_of_range));
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::nth(-4)); }, 0, bq::path_reason::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth(1) / bq::nth(2)); }, 1,
                          bq::path_reason::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth(0) / bq::nth(0)); }, 1,
                          bq::path_reason::out_of_range));
}

BOOST_AUTO_TEST_CASE(a_fallback_is_returned_on_a_miss_instead_of_throwing) {
    auto root = make_list_sample();
    list_tree fallback(-1);
    BOOST_TEST(root.resolve(bq::nth(7), nullptr) == nullptr);
    BOOST_TEST(root.resolve(bq::nth(7), &fallback) == &fallback);
    BOOST_TEST(root.resolve(bq::nth(1) / bq::nth(1), &fallback) ==
               &root.children()[1].children()[1]);
}

BOOST_AUTO_TEST_CASE(constness_follows_the_tree) {
    auto const root = make_list_sample();
    list_tree const const_fallback(-1);
    static_assert(std::is_same_v<decltype(root.resolve(bq::nth(0))), list_tree const&>);
    static_assert(std::is_same_v<decltype(root.resolve(bq::nth(0), nullptr)), list_tree const*>);
    static_assert(std::is_same_v<decltype(make_list_sample().resolve(bq::nth(0))), list_tree&&>);
    static_assert(std::is_same_v<decltype(std::move(root).resolve(bq::nth(0))), list_tree const&&>);
    BOOST_TEST(root.resolve(bq::nth(2)).payload() == 3);
    BOOST_TEST(root.resolve(bq::nth(7), &const_fallback) == &const_fallback);
    BOOST_TEST(root.resolve(bq::nth(-1), nullptr) == &root.children().back());
}

BOOST_AUTO_TEST_CASE(a_descendant_of_a_temporary_tree_is_moved_out) {
    auto const moved = make_list_sample().resolve(bq::nth(1));
    BOOST_TEST(moved.payload() == 2);
    BOOST_TEST(moved.children().size() == 2u);
}

BOOST_AUTO_TEST_CASE(any_resolves_a_child_by_key) {
    auto root = make_map_sample();
    BOOST_TEST(root.resolve(bq::any("net") / bq::any("timeout")).payload() == 30);
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::any("net") / bq::any("port")); }, 1,
                          bq::path_reason::missing));
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::any("dns")); }, 0, bq::path_reason::missing));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(any_resolves_one_of_several_duplicates, Tree, config_trees) {
    auto const root = make_config_sample<Tree>();
    BOOST_TEST(root.resolve(bq::any("net") / bq::any("timeout")).payload() == 30);
    auto const payload = root.resolve(bq::any("item")).payload();
    BOOST_TEST((payload == 10 || payload == 11 || payload == 12));
    BOOST_TEST(root.resolve(bq::any("dns"), nullptr) == nullptr);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(single_resolves_the_only_entry_with_a_key, Tree, config_trees) {
    auto root = make_config_sample<Tree>();
    BOOST_TEST(&root.resolve(bq::single("log")) == &root.children()[2].second);
    BOOST_TEST(root.resolve(bq::single("net") / bq::single("timeout")).payload() == 30);
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::single("item")); }, 0, bq::path_reason::ambiguous));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::single("net") / bq::single("port")); }, 1,
                          bq::path_reason::missing));
    BOOST_TEST(std::as_const(root).resolve(bq::single("item"), nullptr) == nullptr);
}

BOOST_AUTO_TEST_CASE(single_works_on_unique_key_children) {
    auto root = make_map_sample();
    BOOST_TEST(root.resolve(bq::single("net") / bq::single("timeout")).payload() == 30);
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::single("dns")); }, 0, bq::path_reason::missing));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_with_a_key_counts_duplicates_in_sequence_order, Tree,
                              config_trees) {
    auto root = make_config_sample<Tree>();
    root.children().emplace(root.children().begin(), "item", 9);
    BOOST_TEST(root.resolve(bq::nth("item", 0)).payload() == 9);
    BOOST_TEST(root.resolve(bq::nth("item", 1)).payload() == 10);
    BOOST_TEST(root.resolve(bq::nth("item", 3)).payload() == 12);
    BOOST_TEST(root.resolve(bq::nth("item", -1)).payload() == 12);
    BOOST_TEST(root.resolve(bq::nth("item", -2)).payload() == 11);
    BOOST_TEST(root.resolve(bq::nth("item", -4)).payload() == 9);
    BOOST_TEST(&root.resolve(bq::nth("log", -1)) == &root.children()[3].second);
    BOOST_TEST(std::as_const(root).resolve(bq::nth("net", 0) / bq::nth("timeout", -1)).payload() ==
               30);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_with_a_key_reports_missing_keys_and_bad_indices, Tree,
                              config_trees) {
    auto const root = make_config_sample<Tree>();
    for (std::ptrdiff_t const index : {0, -1, 1, -2}) {
        BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("dns", index)); }, 0,
                              bq::path_reason::missing));
    }
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("item", 3)); }, 0,
                          bq::path_reason::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("item", -4)); }, 0,
                          bq::path_reason::out_of_range));
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("item", lowest)); }, 0,
                          bq::path_reason::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("dns", lowest)); }, 0,
                          bq::path_reason::missing));
    BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("net", 0) / bq::nth("timeout", 1)); }, 1,
                          bq::path_reason::out_of_range));
}

BOOST_AUTO_TEST_CASE(nth_with_a_key_indexes_into_sorted_duplicates) {
    auto root = make_flat_sample();
    BOOST_TEST(root.resolve(bq::nth("item", 0)).payload() == 10);
    BOOST_TEST(root.resolve(bq::nth("item", 1)).payload() == 11);
    BOOST_TEST(root.resolve(bq::nth("item", -1)).payload() == 12);
    BOOST_TEST(root.resolve(bq::nth("item", -3)).payload() == 10);
    BOOST_TEST(&root.resolve(bq::nth("log", 0)) == &root.children().nth(3)->second);
    BOOST_TEST(std::as_const(root).resolve(bq::nth("net", -1) / bq::nth("timeout", 0)).payload() ==
               30);
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    for (std::ptrdiff_t const index : {std::ptrdiff_t{3}, std::ptrdiff_t{-4}, lowest}) {
        BOOST_TEST(fails_with([&] { (void)root.resolve(bq::nth("item", index)); }, 0,
                              bq::path_reason::out_of_range));
    }
    BOOST_TEST(
        fails_with([&] { (void)root.resolve(bq::nth("dns", 0)); }, 0, bq::path_reason::missing));
}

BOOST_AUTO_TEST_CASE(a_named_constant_path_resolves_with_heterogeneous_keys) {
    static constexpr auto timeout_path = bq::single("net"sv) / bq::single("timeout"sv);
    static constexpr auto second_item = bq::nth("item"sv, 1);
    static constexpr auto first_entry = bq::nth(0);
    auto const root = make_config_sample<transparent_tree>();
    BOOST_TEST(root.resolve(timeout_path).payload() == 30);
    BOOST_TEST(root.resolve(second_item).payload() == 11);
    BOOST_TEST(root.resolve(bq::any("log"sv)).payload() == 2);
    BOOST_TEST(root.resolve(first_entry / bq::any("timeout"sv)).payload() == 30);
}

BOOST_AUTO_TEST_CASE(keys_may_be_passed_by_reference) {
    std::string const net = "net";
    std::string const timeout = "timeout";
    std::string const item = "item";
    auto const root = make_config_sample();
    BOOST_TEST(root.resolve(bq::any(std::cref(net)) / bq::single(std::cref(timeout))).payload() ==
               30);
    BOOST_TEST(root.resolve(bq::nth(std::cref(item), -3)).payload() == 10);
    BOOST_TEST(make_map_sample().resolve(bq::single(std::cref(net))).payload() == 1);
}

BOOST_AUTO_TEST_SUITE_END()
