#include <bq/doc.hpp>
#include <bq/path.hpp>
#include <bq/segment/locator.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <memory_resource>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace bq::literals;

bq::doc make_profile() {
    return bq::doc{}(bq::single("Sinks") / bq::append("file"),
                     1)(bq::single("Sinks") / bq::append("console"), 2);
}

using bq::test::list_tree;
using locator = bq::locator_segment<std::string_view>;

template <class Tree, class... Args>
concept children_at =
    requires(Tree&& tree, Args const&... args) { std::forward<Tree>(tree).children(args...); };

template <class Tree, class... Args>
concept findable =
    requires(Tree&& tree, Args const&... args) { std::forward<Tree>(tree).find(args...); };

static_assert(children_at<bq::doc&, locator> && children_at<bq::doc const&, locator>);
static_assert(!children_at<bq::doc, locator> && !children_at<bq::doc const, locator>);
static_assert(children_at<bq::doc&, locator, bq::empty_t> &&
              children_at<bq::doc const&, locator, bq::empty_t>);
static_assert(!children_at<bq::doc, locator, bq::empty_t> &&
              !children_at<bq::doc const, locator, bq::empty_t>);
static_assert(children_at<bq::doc&, locator, bq::doc::children_type> &&
              children_at<bq::doc const&, locator, bq::doc::children_type>);
static_assert(!children_at<bq::doc, locator, bq::doc::children_type> &&
              !children_at<bq::doc const, locator, bq::doc::children_type>);
static_assert(findable<bq::doc&, locator, bq::empty_t> &&
              findable<bq::doc const&, locator, bq::empty_t>);
static_assert(!findable<bq::doc, locator, bq::empty_t> &&
              !findable<bq::doc const, locator, bq::empty_t>);
static_assert(children_at<list_tree&, bq::nth_segment, bq::empty_t> &&
              !children_at<list_tree, bq::nth_segment, bq::empty_t>);

static_assert(!children_at<bq::doc&, bq::empty_t> && !findable<bq::doc&, bq::empty_t>);
static_assert(!findable<bq::doc&, bq::empty_t, bq::empty_t>);
static_assert(!children_at<bq::doc&, locator, list_tree::children_type>);

template <class Tree, class Fallback>
concept children_at_with_fallback = requires(Tree& tree, locator const& p, Fallback&& fallback) {
    tree.children(p, std::forward<Fallback>(fallback));
};

static_assert(children_at_with_fallback<bq::doc, bq::doc::children_type const&> &&
              children_at_with_fallback<bq::doc, bq::doc::children_type&>);
static_assert(!children_at_with_fallback<bq::doc, bq::doc::children_type> &&
              !children_at_with_fallback<bq::doc const, bq::doc::children_type> &&
              !children_at_with_fallback<bq::doc, bq::doc::children_type const>);

template <class Tree>
concept resolves_empty = requires(Tree& tree) { tree.at(bq::empty); } || requires(Tree& tree) {
    tree[bq::empty];
} || requires(Tree& tree) { tree.erase(bq::empty); };

template <class Tree, class Path>
concept reads_empty =
    requires(Tree& tree, Path const& p) { tree.template as<int>(bq::empty); } ||
    requires(Tree& tree, Path const& p) { tree.template as<int>(p, bq::empty); } ||
    requires(Tree& tree, Path const& p) { tree(p, bq::empty); };

static_assert(!resolves_empty<bq::doc> && !reads_empty<bq::doc, locator>);
static_assert(!std::is_convertible_v<bq::empty_t, bq::doc::children_type>);
static_assert(!std::is_convertible_v<bq::empty_t, bq::doc const*>);

template <class Children>
std::vector<std::string> keys_of(Children const& children) {
    auto const keys = children | std::views::keys;
    return {keys.begin(), keys.end()};
}

BOOST_AUTO_TEST_SUITE(children_at_path)

BOOST_AUTO_TEST_CASE(children_at_a_path_returns_the_children_of_the_hit) {
    auto profile = make_profile();
    auto& sinks = profile.children("Sinks"_loc);
    static_assert(std::is_same_v<decltype(profile.children("Sinks"_loc)), bq::doc::children_type&>);
    BOOST_TEST(&sinks == &profile.at("Sinks"_loc).children());
    BOOST_TEST((keys_of(sinks) == std::vector<std::string>{"file", "console"}));
}

BOOST_AUTO_TEST_CASE(children_at_a_path_on_a_const_tree_returns_const_children) {
    auto const profile = make_profile();
    static_assert(
        std::is_same_v<decltype(profile.children("Sinks"_loc)), bq::doc::children_type const&>);
    BOOST_TEST(&profile.children("Sinks"_loc) == &profile.at("Sinks"_loc).children());
}

BOOST_AUTO_TEST_CASE(children_at_a_path_throws_a_resolution_error_on_a_miss) {
    auto profile = make_profile();
    auto const& const_profile = profile;
    BOOST_CHECK_THROW(std::ignore = profile.children("Sources"_loc), bq::resolution_error);
    BOOST_CHECK_THROW(std::ignore = const_profile.children("Sinks/file/x"_loc),
                      bq::resolution_error);
}

BOOST_AUTO_TEST_CASE(children_with_empty_returns_the_children_of_the_hit) {
    auto profile = make_profile();
    static_assert(std::is_same_v<decltype(profile.children("Sinks"_loc, bq::empty)),
                                 bq::doc::children_type const&>);
    BOOST_TEST(&profile.children("Sinks"_loc, bq::empty) == &profile.at("Sinks"_loc).children());
}

BOOST_AUTO_TEST_CASE(children_with_empty_returns_one_shared_empty_object_on_a_miss) {
    auto profile = make_profile();
    auto const& missing = profile.children("Sources"_loc, bq::empty);
    BOOST_TEST(missing.empty());
    BOOST_TEST(&missing == &std::as_const(profile).children("Sinks/x"_loc, bq::empty));
    bq::doc const other;
    BOOST_TEST(&missing == &other.children("Sinks"_loc, bq::empty));
}

BOOST_AUTO_TEST_CASE(children_with_a_fallback_returns_the_fallback_only_on_a_miss) {
    auto profile = make_profile();
    auto const fallback = make_profile().children();
    static_assert(std::is_same_v<decltype(profile.children("Sinks"_loc, fallback)),
                                 bq::doc::children_type const&>);
    BOOST_TEST(&profile.children("Sources"_loc, fallback) == &fallback);
    BOOST_TEST(&profile.children("Sinks"_loc, fallback) == &profile.at("Sinks"_loc).children());
}

BOOST_AUTO_TEST_CASE(find_with_empty_returns_the_hit_or_one_shared_empty_tree) {
    auto profile = make_profile();
    static_assert(std::is_same_v<decltype(profile.find("Sinks"_loc, bq::empty)), bq::doc const*>);
    BOOST_TEST(profile.find("Sinks/file"_loc, bq::empty) == &profile.at("Sinks/file"_loc));
    auto const* const missing = profile.find("Sources"_loc, bq::empty);
    BOOST_TEST_REQUIRE(missing != nullptr);
    BOOST_TEST((*missing == bq::doc{}));
    bq::doc const other;
    BOOST_TEST(other.find("Sinks"_loc, bq::empty) == missing);
}

BOOST_AUTO_TEST_CASE(children_at_a_path_works_on_vector_children) {
    auto tree = bq::test::make_list_sample();
    static_assert(std::is_same_v<decltype(tree.children(bq::nth(1))), list_tree::children_type&>);
    BOOST_TEST(&tree.children(bq::nth(1)) == &tree.at(bq::nth(1)).children());
    BOOST_CHECK_THROW(std::ignore = tree.children(bq::nth(9)), bq::resolution_error);
    BOOST_TEST(tree.children(bq::nth(1), bq::empty).size() == 2U);
    BOOST_TEST(tree.children(bq::nth(9), bq::empty).empty());
    list_tree::children_type const fallback{list_tree(7)};
    BOOST_TEST(&tree.children(bq::nth(9), fallback) == &fallback);
    auto const* const missing = tree.find(bq::nth(9), bq::empty);
    BOOST_TEST_REQUIRE(missing != nullptr);
    BOOST_TEST((*missing == list_tree{}));
}

BOOST_AUTO_TEST_CASE(children_at_a_path_works_on_a_pmr_document) {
    std::pmr::monotonic_buffer_resource arena;
    bq::pmr::doc profile(&arena);
    profile(bq::single("Sinks") / bq::append("file"), 1);
    static_assert(
        std::is_same_v<decltype(profile.children("Sinks"_loc)), bq::pmr::doc::children_type&>);
    BOOST_TEST(&profile.children("Sinks"_loc) == &profile.at("Sinks"_loc).children());
    BOOST_TEST(keys_of(profile.children("Sinks"_loc, bq::empty)) ==
               std::vector<std::string>{"file"});
    auto const& missing = profile.children("Sources"_loc, bq::empty);
    BOOST_TEST(missing.empty());
    BOOST_TEST((missing.get_allocator().resource() == std::pmr::get_default_resource()));
    auto const* const empty_tree = profile.find("Sources"_loc, bq::empty);
    BOOST_TEST(empty_tree->children().empty());
    BOOST_TEST(&empty_tree->children() != &missing);
}

BOOST_AUTO_TEST_SUITE_END()

} // namespace
