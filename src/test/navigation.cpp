#include <bq/doc.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/container/flat_map.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <memory_resource>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::test::config_tree;
using bq::test::copies_during;
using bq::test::counted_key;
using bq::test::counted_tree;
using bq::test::fails_with;
using bq::test::list_tree;
using bq::test::list_trees;
using bq::test::make_counted_sample;
using bq::test::make_list_sample;
using bq::test::make_map_sample;
using bq::test::map_tree;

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

using indexed_config_tree =
    bq::assoc_tree<std::string, int, std::hash<std::string>, std::equal_to<std::string>,
                   std::allocator<void>, bq::compact_vector, 2>;
using vector_config_tree = bq::assoc_tree<std::string, int, std::hash<std::string>,
                                          std::equal_to<std::string>, std::allocator<void>,
                                          std::vector, 2>;
using config_trees = std::tuple<config_tree, indexed_config_tree, vector_config_tree>;

template <std::size_t IndexThreshold>
struct scan_only {
    template <class T>
    struct multimap
        : bq::ordered_multimap<std::string, T, std::hash<std::string>, std::equal_to<std::string>,
                               std::allocator<std::pair<std::string const, T>>, bq::compact_vector,
                               IndexThreshold> {
        using bq::ordered_multimap<std::string, T, std::hash<std::string>,
                                   std::equal_to<std::string>,
                                   std::allocator<std::pair<std::string const, T>>,
                                   bq::compact_vector, IndexThreshold>::ordered_multimap;

        void find_nth() = delete;
    };
};

using scanning_trees =
    std::tuple<bq::tree<int, scan_only<16>::multimap>, bq::tree<int, scan_only<0>::multimap>>;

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

using transparent_tree = bq::assoc_tree<std::string, int, string_hash, std::equal_to<>>;

static_assert(std::is_same_v<decltype(bq::single("a")), bq::single_segment<std::string_view>>);
static_assert(std::is_same_v<decltype(bq::any(L"a")), bq::any_segment<std::wstring_view>>);
static_assert(std::is_same_v<decltype(bq::nth(u8"a", 0)), bq::nth_key_segment<std::u8string_view>>);
static_assert(std::is_same_v<decltype(bq::append(u"a")), bq::append_segment<std::u16string_view>>);
static_assert(
    std::is_same_v<decltype(bq::prepend(U"a")), bq::prepend_segment<std::u32string_view>>);
static_assert(std::is_same_v<decltype(bq::single(std::declval<char*>())),
                             bq::single_segment<std::string_view>>);
static_assert(std::is_same_v<decltype(bq::single(std::declval<wchar_t const* const&>())),
                             bq::single_segment<std::wstring_view>>);
static_assert(std::is_same_v<decltype(bq::single(std::declval<char (&)[4]>())),
                             bq::single_segment<std::string_view>>);
static_assert(std::is_same_v<decltype(bq::single(std::string_view("a"))),
                             bq::single_segment<std::string_view>>);
static_assert(std::is_same_v<decltype(bq::single(std::declval<std::string&>())),
                             bq::single_segment<std::string>>);
static_assert(std::is_same_v<decltype(bq::single(std::declval<signed char const*>())),
                             bq::single_segment<signed char const*>>);
static_assert(
    std::is_same_v<decltype(bq::single(std::declval<int (&)[2]>())), bq::single_segment<int*>>);
static_assert(std::is_same_v<decltype(bq::any(std::string("a"))), bq::any_segment<std::string>>);
static_assert(std::is_same_v<decltype(bq::nth(std::cref(std::declval<std::string const&>()), 1)),
                             bq::nth_key_segment<std::reference_wrapper<std::string const>>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / bq::single("a") / bq::nth("b", 1)),
                             bq::path<bq::nth_segment, bq::single_segment<std::string_view>,
                                      bq::nth_key_segment<std::string_view>>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / (bq::nth(1) / bq::nth(2))),
                             bq::path<bq::nth_segment, bq::nth_segment, bq::nth_segment>>);
static_assert(
    std::is_same_v<decltype((bq::nth(0) / bq::nth(1)) / (bq::nth(2) / bq::nth(3))),
                   bq::path<bq::nth_segment, bq::nth_segment, bq::nth_segment, bq::nth_segment>>);

static_assert(std::is_same_v<decltype(bq::path{bq::nth(0), bq::single("a")}),
                             bq::path<bq::nth_segment, bq::single_segment<std::string_view>>>);

constexpr auto constant_path = bq::path{bq::nth(0), bq::nth(1)};
static_assert([] {
    std::array children{1, 2};
    return std::get<1>(constant_path.segments()).select(children) == std::next(children.begin());
}());

template <class Lhs, class Rhs>
concept divisible = requires(Lhs const& lhs, Rhs const& rhs) { lhs / rhs; };

static_assert(!divisible<int, bq::nth_segment>);
static_assert(!divisible<bq::nth_segment, char const*>);
static_assert(!divisible<std::string, std::string>);
static_assert(!divisible<std::tuple<int>, bq::nth_segment>);

template <class Tree, class Path>
concept resolvable = requires(Tree& tree, Path const& p) {
    tree.at(p);
    tree.find(p);
    tree.find(p, nullptr);
};

template <class Tree, class Path>
concept findable = requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).find(p); };

template <class Tree, class Path>
concept findable_with_fallback =
    requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree).find(p, nullptr); };

static_assert(findable<list_tree&, bq::nth_segment>);
static_assert(findable<list_tree const&, bq::nth_segment>);
static_assert(!findable<list_tree, bq::nth_segment>);
static_assert(!findable<list_tree const, bq::nth_segment>);
static_assert(findable_with_fallback<list_tree&, bq::nth_segment>);
static_assert(findable_with_fallback<list_tree const&, bq::nth_segment>);
static_assert(!findable_with_fallback<list_tree, bq::nth_segment>);
static_assert(!findable_with_fallback<list_tree const, bq::nth_segment>);

static_assert(resolvable<list_tree, bq::nth_segment>);
static_assert(resolvable<bq::test::compact_list_tree, bq::nth_segment>);
static_assert(findable<bq::test::compact_list_tree const&, bq::nth_segment>);
static_assert(!resolvable<list_tree, bq::any_segment<int>>);
static_assert(!resolvable<list_tree, bq::path<bq::nth_segment, bq::single_segment<int>>>);
static_assert(resolvable<map_tree const,
                         bq::path<bq::any_segment<char const*>, bq::single_segment<char const*>>>);
static_assert(!resolvable<map_tree, bq::nth_segment>);
static_assert(!resolvable<map_tree, bq::nth_key_segment<char const*>>);
static_assert(
    resolvable<config_tree const, bq::path<bq::nth_segment, bq::nth_key_segment<char const*>>>);
static_assert(!resolvable<list_tree, int>);
static_assert(!resolvable<list_tree, std::tuple<bq::nth_segment>>);
static_assert(!resolvable<config_tree, std::tuple<bq::any_segment<char const*>, bq::nth_segment>>);
static_assert(resolvable<flat_tree const, bq::nth_key_segment<char const*>>);
static_assert(
    resolvable<map_tree const,
               bq::path<bq::any_segment<std::string_view>, bq::single_segment<std::string_view>>>);
static_assert(
    resolvable<config_tree const,
               bq::path<bq::any_segment<std::string_view>, bq::single_segment<std::string_view>,
                        bq::nth_key_segment<std::string_view>>>);
static_assert(
    resolvable<flat_tree const,
               bq::path<bq::any_segment<std::string_view>, bq::single_segment<std::string_view>,
                        bq::nth_key_segment<std::string_view>>>);

template <class... Segments>
concept nameable_path = requires { typename bq::path<Segments...>; };

static_assert(nameable_path<bq::nth_segment>);
static_assert(nameable_path<>);
static_assert(std::is_same_v<decltype(bq::self), bq::path<> const>);
static_assert(std::is_same_v<decltype(bq::self / bq::self), bq::path<>>);
static_assert(std::is_same_v<decltype(bq::self / bq::nth(0)), bq::path<bq::nth_segment>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / bq::self), bq::path<bq::nth_segment>>);
static_assert(std::is_same_v<decltype(bq::nth(0) / bq::self / bq::single("a")),
                             bq::path<bq::nth_segment, bq::single_segment<std::string_view>>>);
static_assert([] {
    std::array children{1, 2, 3};
    return std::get<0>((bq::self / bq::nth(2) / bq::self).segments()).select(children) ==
           std::next(children.begin(), 2);
}());

static_assert(std::is_base_of_v<std::out_of_range, bq::resolution_error>);

struct transfers {
    int copies;
    int moves;

    friend bool operator==(transfers const&, transfers const&) = default;
};

std::ostream& operator<<(std::ostream& out, transfers const& counted) {
    return out << counted.copies << " copies, " << counted.moves << " moves";
}

transfers transfers_during(auto action) {
    counted_key::copies = 0;
    counted_key::moves = 0;
    action();
    return {counted_key::copies, counted_key::moves};
}

} // namespace

BOOST_AUTO_TEST_SUITE(navigation)

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_resolves_a_child_by_position, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(root.at(bq::nth(1)).payload() == 2);
    BOOST_TEST(&root.at(bq::nth(0)) == &root.children()[0]);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_path_resolves_one_segment_per_level, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(root.at(bq::nth(1) / bq::nth(0)).payload() == 21);
    BOOST_TEST(root.at(bq::nth(-2) / bq::nth(-1)).payload() == 22);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_index_outside_the_children_throws_out_of_range_at_its_depth, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::nth(3)); }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::nth(-4)); }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth(1) / bq::nth(2)); }, 1,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth(0) / bq::nth(0)); }, 1,
                          bq::resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_path_resolves_to_the_tree_where_resolution_starts, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    auto const& const_root = root;
    BOOST_TEST(&root.at(bq::self) == &root);
    BOOST_TEST(&const_root.at(bq::self) == &root);
    BOOST_TEST(root.find(bq::self) == &root);
    BOOST_TEST(&root.at(bq::nth(1) / bq::self) == &root.children()[1]);
    BOOST_TEST(root.at(bq::self / bq::nth(1) / bq::self / bq::nth(0)).payload() == 21);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(find_returns_a_null_pointer_on_a_miss_by_default, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    static_assert(std::is_same_v<decltype(root.find(bq::nth(0))), Tree*>);
    BOOST_TEST(root.find(bq::nth(7)) == nullptr);
    BOOST_TEST(root.find(bq::nth(1) / bq::nth(5)) == nullptr);
    BOOST_TEST(root.find(bq::nth(1) / bq::nth(0)) == &root.children()[1].children()[0]);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_fallback_is_returned_on_a_miss_instead_of_throwing, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    Tree fallback(-1);
    BOOST_TEST(root.find(bq::nth(7), nullptr) == nullptr);
    BOOST_TEST(root.find(bq::nth(7), &fallback) == &fallback);
    BOOST_TEST(root.find(bq::nth(1) / bq::nth(1), &fallback) == &root.children()[1].children()[1]);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(constness_follows_the_tree, Tree, list_trees) {
    auto const root = make_list_sample<Tree>();
    Tree const const_fallback(-1);
    static_assert(std::is_same_v<decltype(root.at(bq::nth(0))), Tree const&>);
    static_assert(std::is_same_v<decltype(root.find(bq::nth(0), nullptr)), Tree const*>);
    static_assert(std::is_same_v<decltype(root.find(bq::nth(0))), Tree const*>);
    static_assert(std::is_same_v<decltype(make_list_sample<Tree>().at(bq::nth(0))), Tree&&>);
    static_assert(std::is_same_v<decltype(std::move(root).at(bq::nth(0))), Tree const&&>);
    BOOST_TEST(root.at(bq::nth(2)).payload() == 3);
    BOOST_TEST(root.find(bq::nth(7), &const_fallback) == &const_fallback);
    BOOST_TEST(root.find(bq::nth(-1), nullptr) == &root.children().back());
    BOOST_TEST(root.find(bq::nth(7)) == nullptr);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_descendant_of_a_temporary_tree_is_moved_out, Tree, list_trees) {
    auto const moved = make_list_sample<Tree>().at(bq::nth(1));
    BOOST_TEST(moved.payload() == 2);
    BOOST_TEST(moved.children().size() == 2u);
}

BOOST_AUTO_TEST_CASE(any_resolves_a_child_by_key) {
    auto root = make_map_sample();
    BOOST_TEST(root.at(bq::any("net") / bq::any("timeout")).payload() == 30);
    BOOST_TEST(fails_with([&] { (void)root.at(bq::any("net") / bq::any("port")); }, 1,
                          bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::any("dns")); }, 0, bq::resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(any_resolves_one_of_several_duplicates, Tree, config_trees) {
    auto const root = make_config_sample<Tree>();
    BOOST_TEST(root.at(bq::any("net") / bq::any("timeout")).payload() == 30);
    auto const payload = root.at(bq::any("item")).payload();
    BOOST_TEST((payload == 10 || payload == 11 || payload == 12));
    BOOST_TEST(root.find(bq::any("dns"), nullptr) == nullptr);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(single_resolves_the_only_entry_with_a_key, Tree, config_trees) {
    auto root = make_config_sample<Tree>();
    BOOST_TEST(&root.at(bq::single("log")) == &root.children()[2].second);
    BOOST_TEST(root.at(bq::single("net") / bq::single("timeout")).payload() == 30);
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::single("item")); }, 0, bq::resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::single("net") / bq::single("port")); }, 1,
                          bq::resolution_errc::missing));
    BOOST_TEST(std::as_const(root).find(bq::single("item"), nullptr) == nullptr);
}

BOOST_AUTO_TEST_CASE(single_works_on_unique_key_children) {
    auto root = make_map_sample();
    BOOST_TEST(root.at(bq::single("net") / bq::single("timeout")).payload() == 30);
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::single("dns")); }, 0, bq::resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_with_a_key_counts_duplicates_in_sequence_order, Tree,
                              config_trees) {
    auto root = make_config_sample<Tree>();
    root.children().emplace(root.children().begin(), "item", 9);
    BOOST_TEST(root.at(bq::nth("item", 0)).payload() == 9);
    BOOST_TEST(root.at(bq::nth("item", 1)).payload() == 10);
    BOOST_TEST(root.at(bq::nth("item", 3)).payload() == 12);
    BOOST_TEST(root.at(bq::nth("item", -1)).payload() == 12);
    BOOST_TEST(root.at(bq::nth("item", -2)).payload() == 11);
    BOOST_TEST(root.at(bq::nth("item", -4)).payload() == 9);
    BOOST_TEST(&root.at(bq::nth("log", -1)) == &root.children()[3].second);
    BOOST_TEST(std::as_const(root).at(bq::nth("net", 0) / bq::nth("timeout", -1)).payload() == 30);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_with_a_key_reports_missing_keys_and_bad_indices, Tree,
                              config_trees) {
    auto const root = make_config_sample<Tree>();
    for (std::ptrdiff_t const index : {0, -1, 1, -2}) {
        BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("dns", index)); }, 0,
                              bq::resolution_errc::missing));
    }
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("item", 3)); }, 0,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("item", -4)); }, 0,
                          bq::resolution_errc::out_of_range));
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("item", lowest)); }, 0,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("dns", lowest)); }, 0,
                          bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("net", 0) / bq::nth("timeout", 1)); }, 1,
                          bq::resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_with_a_key_scans_children_without_find_nth, Tree,
                              scanning_trees) {
    static_assert(!requires(Tree::children_type& children) { children.find_nth("item", 0); });
    auto root = make_config_sample<Tree>();
    root.children().emplace(root.children().begin(), "item", 9);
    auto const& const_root = root;
    for (auto const& [index, payload] :
         {std::pair{0, 9}, {1, 10}, {3, 12}, {-1, 12}, {-2, 11}, {-4, 9}}) {
        BOOST_TEST(const_root.at(bq::nth("item", index)).payload() == payload);
    }
    BOOST_TEST(&root.at(bq::nth("log", -1)) == &root.children()[3].second);
    BOOST_TEST(root.at(bq::nth("net", 0) / bq::nth("timeout", -1)).payload() == 30);
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    for (std::ptrdiff_t const index :
         {std::ptrdiff_t{0}, std::ptrdiff_t{-1}, std::ptrdiff_t{2}, lowest}) {
        BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("dns", index)); }, 0,
                              bq::resolution_errc::missing));
    }
    for (std::ptrdiff_t const index : {std::ptrdiff_t{4}, std::ptrdiff_t{-5}, lowest}) {
        BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("item", index)); }, 0,
                              bq::resolution_errc::out_of_range));
    }
}

BOOST_AUTO_TEST_CASE(nth_with_a_key_indexes_into_sorted_duplicates) {
    auto root = make_flat_sample();
    BOOST_TEST(root.at(bq::nth("item", 0)).payload() == 10);
    BOOST_TEST(root.at(bq::nth("item", 1)).payload() == 11);
    BOOST_TEST(root.at(bq::nth("item", -1)).payload() == 12);
    BOOST_TEST(root.at(bq::nth("item", -3)).payload() == 10);
    BOOST_TEST(&root.at(bq::nth("log", 0)) == &root.children().nth(3)->second);
    BOOST_TEST(std::as_const(root).at(bq::nth("net", -1) / bq::nth("timeout", 0)).payload() == 30);
    auto const lowest = std::numeric_limits<std::ptrdiff_t>::min();
    for (std::ptrdiff_t const index : {std::ptrdiff_t{3}, std::ptrdiff_t{-4}, lowest}) {
        BOOST_TEST(fails_with([&] { (void)root.at(bq::nth("item", index)); }, 0,
                              bq::resolution_errc::out_of_range));
    }
    BOOST_TEST(
        fails_with([&] { (void)root.at(bq::nth("dns", 0)); }, 0, bq::resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE(a_named_constant_path_resolves_with_heterogeneous_keys) {
    static constexpr auto timeout_path = bq::single("net"sv) / bq::single("timeout"sv);
    static constexpr auto second_item = bq::nth("item"sv, 1);
    static constexpr auto first_entry = bq::nth(0);
    auto const root = make_config_sample<transparent_tree>();
    BOOST_TEST(root.at(timeout_path).payload() == 30);
    BOOST_TEST(root.at(second_item).payload() == 11);
    BOOST_TEST(root.at(bq::any("log"sv)).payload() == 2);
    BOOST_TEST(root.at(first_entry / bq::any("timeout"sv)).payload() == 30);
}

BOOST_AUTO_TEST_CASE(a_converted_text_key_is_converted_once_per_selection) {
    bq::pmr::assoc_tree<std::pmr::string, int> root(0);
    auto const key = bq::test::long_text('k');
    auto const other = bq::test::long_text('m');
    root.children().emplace_back(key, 1);
    root.children().emplace_back(key, 2);
    bq::test::counting_resource resource;
    bq::test::default_resource_scope const scope(&resource);
    auto const per_conversion = [&] {
        std::pmr::string const converted(std::string_view{key});
        return resource.allocations.size();
    }();
    resource.allocations.clear();
    BOOST_TEST_REQUIRE(per_conversion != 0u);
    BOOST_TEST(root.at(bq::nth(std::string_view(key), -1)).payload() == 2);
    BOOST_TEST(resource.allocations.size() == 1 * per_conversion);
    BOOST_TEST(root.at(bq::nth(std::string_view(key), 1)).payload() == 2);
    BOOST_TEST(resource.allocations.size() == 2 * per_conversion);
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth(std::string_view(key), 2)); }, 0,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST(resource.allocations.size() == 3 * per_conversion);
    BOOST_TEST(fails_with([&] { (void)root.at(bq::nth(std::string_view(other), 0)); }, 0,
                          bq::resolution_errc::missing));
    BOOST_TEST(resource.allocations.size() == 4 * per_conversion);
    BOOST_TEST(fails_with([&] { (void)root.at(bq::single(std::string_view(key))); }, 0,
                          bq::resolution_errc::ambiguous));
    BOOST_TEST(resource.allocations.size() == 5 * per_conversion);
    BOOST_TEST(root.find(bq::any(std::string_view(other))) == nullptr);
    BOOST_TEST(resource.allocations.size() == 6 * per_conversion);
}

BOOST_AUTO_TEST_CASE(keys_may_be_passed_by_reference) {
    std::string const net = "net";
    std::string const timeout = "timeout";
    std::string const item = "item";
    auto const root = make_config_sample();
    BOOST_TEST(root.at(bq::any(std::cref(net)) / bq::single(std::cref(timeout))).payload() == 30);
    BOOST_TEST(root.at(bq::nth(std::cref(item), -3)).payload() == 10);
    BOOST_TEST(make_map_sample().at(bq::single(std::cref(net))).payload() == 1);
}

BOOST_AUTO_TEST_CASE(resolving_with_a_single_segment_copies_no_key) {
    auto root = make_counted_sample();
    auto const segment = bq::any(counted_key(1));
    counted_tree* found = nullptr;
    BOOST_TEST(copies_during([&] { found = root.find(segment); }) == 0);
    BOOST_TEST(found == &root.children()[0].second);
    BOOST_TEST(copies_during([&] { (void)root.at(bq::single(counted_key(2))); }) == 0);
}

BOOST_AUTO_TEST_CASE(resolving_with_a_one_segment_path_costs_the_same_as_its_segment) {
    auto root = make_counted_sample();
    auto const p = bq::path(bq::single(counted_key(2)));
    BOOST_TEST(copies_during([&] { (void)root.find(p); }) == 0);
    BOOST_TEST(copies_during([&] { (void)root.at(p); }) == 0);
}

BOOST_AUTO_TEST_CASE(composition_copies_keys_of_lvalue_operands_only) {
    auto const a = bq::any(counted_key(1));
    auto b = bq::any(counted_key(2));
    auto const ab = a / bq::any(counted_key(2));
    auto cd = bq::any(counted_key(3)) / bq::any(counted_key(4));
    BOOST_TEST(copies_during([&] { (void)(a / b); }) == 2);
    BOOST_TEST(copies_during([&] { (void)(a / std::move(b)); }) == 1);
    BOOST_TEST(copies_during([&] { (void)(ab / ab); }) == 4);
    BOOST_TEST(copies_during([&] { (void)(ab / std::move(cd)); }) == 2);
    BOOST_TEST(copies_during([&] { (void)(a / ab); }) == 3);
}

BOOST_AUTO_TEST_CASE(composition_copies_no_key_from_movable_rvalues) {
    auto ab = bq::any(counted_key(1)) / bq::any(counted_key(2));
    auto c = bq::single(counted_key(3));
    BOOST_TEST(copies_during([&] {
                   (void)(bq::any(counted_key(1)) / bq::single(counted_key(2)) /
                          bq::any(counted_key(3)) / bq::nth(0));
               }) == 0);
    BOOST_TEST(copies_during([&] { (void)(std::move(ab) / std::move(c)); }) == 0);
}

BOOST_AUTO_TEST_CASE(direct_construction_transfers_each_key_once) {
    auto const a = bq::any(counted_key(1));
    auto b = bq::single(counted_key(2));
    BOOST_TEST(transfers_during([&] { (void)bq::path{a, std::move(b), bq::nth(0)}; }) ==
               (transfers{1, 1}));
}

BOOST_AUTO_TEST_CASE(character_arrays_are_borrowed_up_to_their_first_null) {
    auto root = make_config_sample();
    char key[8] = {'n', 'e', 't', '\0', 'x'};
    auto const segment = bq::single(key);
    BOOST_TEST(&root.at(segment) == &root.at(bq::single(std::string("net"))));
    key[0] = 'l';
    key[1] = 'o';
    key[2] = 'g';
    BOOST_TEST(root.at(segment).payload() == 2);
}

BOOST_AUTO_TEST_CASE(view_keys_resolve_in_children_without_heterogeneous_lookup) {
    auto config = make_config_sample();
    BOOST_TEST(config.at(bq::single("net") / bq::any("timeout")).payload() == 30);
    BOOST_TEST(config.at(bq::nth("item", -1)).payload() == 12);
    auto map = make_map_sample();
    BOOST_TEST(map.at(bq::single("net") / bq::single("timeout")).payload() == 30);
    auto flat = make_flat_sample();
    BOOST_TEST(flat.at(bq::nth("item", 1)).payload() == 11);
}

BOOST_AUTO_TEST_SUITE_END()
