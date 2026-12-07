#include <bq/codec/binary.hpp>
#include <bq/doc.hpp>
#include <bq/path.hpp>
#include <bq/segment/locator.hpp>
#include <bq/views.hpp>

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <cstddef>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace bq::literals;

bq::doc make_ports() {
    return bq::doc{}(bq::single("ports") / bq::append("port"),
                     80)(bq::single("ports") / bq::append("port"), 443);
}

bq::doc make_names() {
    return bq::doc{}(bq::single("names") / bq::append("name"),
                     "ada")(bq::single("names") / bq::append("name"),
                            "grace")(bq::single("names") / bq::append("name"), "x1");
}

template <class Range, class Adaptor>
concept pipeable =
    requires(Range&& range, Adaptor const& adaptor) { std::forward<Range>(range) | adaptor; };

using entries = bq::doc::children_type&;
using trees = decltype(std::declval<entries>() | std::views::values);

static_assert(pipeable<trees, decltype(bq::views::as<int>)>);
static_assert(pipeable<trees, decltype(bq::views::as<int>(0))>);
static_assert(!pipeable<entries, decltype(bq::views::as<int>)>);
static_assert(!pipeable<entries, decltype(bq::views::as<int>(0))>);
static_assert(!std::invocable<decltype(bq::views::as<int>), entries>);
static_assert(!pipeable<std::vector<int>&, decltype(bq::views::as<int>)>);

template <class T, class Policy>
concept takes_policy =
    requires(Policy&& policy) { bq::views::as<T>(std::forward<Policy>(policy)); };

static_assert(!takes_policy<int, std::vector<int>> && !takes_policy<int, std::vector<int>&>);
static_assert(!takes_policy<std::string, std::vector<std::string>>);
static_assert(takes_policy<int, std::nullopt_t> && takes_policy<int&, std::nullptr_t>);
static_assert(takes_policy<int, int> && takes_policy<std::string, char const (&)[2]>);
static_assert(takes_policy<std::string, std::string> &&
              takes_policy<std::string_view, std::string>);

template <class Adaptor>
concept composes_with_take = requires(Adaptor const& adaptor) { adaptor | std::views::take(1); };

static_assert(composes_with_take<decltype(bq::views::as<int>)> &&
              composes_with_take<decltype(bq::views::as<int>(0))>);

using int_view = decltype(std::declval<trees>() | bq::views::as<int>);
static_assert(std::ranges::bidirectional_range<int_view> && std::ranges::sized_range<int_view>);
static_assert(std::ranges::common_range<int_view>);

using list_trees = decltype(std::declval<std::vector<bq::doc>&>() | bq::views::as<int>);
static_assert(std::ranges::random_access_range<list_trees> && std::ranges::sized_range<list_trees>);
static_assert(!std::ranges::borrowed_range<list_trees>);

static_assert(std::ranges::input_range<decltype(std::declval<entries>() |
                                                (std::views::values | bq::views::as<int>(0)))>);

} // namespace

BOOST_AUTO_TEST_SUITE(views_as)

BOOST_AUTO_TEST_CASE(as_int_reads_each_tree_of_a_range) {
    auto d = make_ports();
    auto ports = d.children("ports"_loc) | std::views::values | bq::views::as<int>;
    BOOST_TEST((std::ranges::to<std::vector>(ports)) == (std::vector{80, 443}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(adaptor_composes_with_values_before_a_range) {
    auto d = make_ports();
    auto ints = std::views::values | bq::views::as<int>;
    BOOST_TEST((std::ranges::to<std::vector>(d.children("ports"_loc) | ints)) ==
                   (std::vector{80, 443}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(adaptor_composes_with_a_std_adaptor_after_it) {
    auto d = make_ports();
    auto first = bq::views::as<int> | std::views::take(1);
    BOOST_TEST((std::ranges::to<std::vector>(d.children("ports"_loc) | std::views::values |
                                             first)) == (std::vector{80}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(as_int_works_on_children_with_an_empty_fallback) {
    auto const d = make_ports();
    std::vector<int> found;
    for (int port :
         d.children("missing"_loc, bq::empty) | std::views::values | bq::views::as<int>) {
        found.push_back(port);
    }
    BOOST_TEST(found.empty());
    for (int port : d.children("ports"_loc, bq::empty) | std::views::values | bq::views::as<int>) {
        found.push_back(port);
    }
    BOOST_TEST(found == (std::vector{80, 443}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(a_failed_conversion_throws_when_the_element_is_read) {
    auto d = make_names();
    auto ints = d.children("names"_loc) | std::views::values | bq::views::as<int>;
    BOOST_CHECK_THROW(std::ignore = *ints.begin(), bq::conversion_error);
}

BOOST_AUTO_TEST_CASE(as_string_returns_owning_strings) {
    auto d = make_names();
    auto names = d.children("names"_loc) | std::views::values | bq::views::as<std::string>;
    static_assert(std::same_as<std::ranges::range_reference_t<decltype(names)>, std::string>);
    BOOST_TEST((std::ranges::to<std::vector>(names)) ==
                   (std::vector<std::string>{"ada", "grace", "x1"}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(as_string_view_borrows_from_each_tree) {
    auto d = make_names();
    auto names = d.children("names"_loc) | std::views::values | bq::views::as<std::string_view>;
    auto const first = *names.begin();
    BOOST_TEST(first == "ada");
    BOOST_TEST(static_cast<void const*>(first.data()) ==
               static_cast<void const*>(d.at("names/name#0"_loc).payload().data()));
}

BOOST_AUTO_TEST_CASE(as_flexarray_view_borrows_from_each_tree) {
    auto d = make_names();
    auto views = d.children("names"_loc) | std::views::values |
                 bq::views::as<bq::flexarray_view<std::byte const>>;
    BOOST_TEST((*views.begin()).size() == 3U);
    BOOST_TEST(static_cast<void const*>((*views.begin()).data()) ==
               static_cast<void const*>(d.at("names/name#0"_loc).payload().data()));
}

BOOST_AUTO_TEST_CASE(optional_policy_returns_empty_on_a_failed_conversion) {
    auto d = make_names();
    auto ints = d.children("names"_loc) | std::views::values | bq::views::as<int>(std::nullopt);
    static_assert(std::same_as<std::ranges::range_reference_t<decltype(ints)>, std::optional<int>>);
    d.put("names/name#2"_loc, 7);
    auto const found = std::ranges::to<std::vector>(ints);
    BOOST_TEST(found.size() == 3U);
    BOOST_TEST(!found[0].has_value());
    BOOST_TEST(!found[1].has_value());
    BOOST_TEST(found[2].value() == 7);
}

BOOST_AUTO_TEST_CASE(fallback_policy_replaces_a_failed_conversion) {
    auto d = make_ports();
    d.put("ports/port#1"_loc, "not a number");
    auto ints = d.children("ports"_loc) | std::views::values | bq::views::as<int>(-1);
    BOOST_TEST((std::ranges::to<std::vector>(ints)) == (std::vector{80, -1}),
               boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(pointer_policy_returns_null_on_a_failed_borrow) {
    auto d = make_names();
    d.put("names/name#1"_loc, bq::bin(42));
    auto pointers = d.children("names"_loc) | std::views::values | bq::views::as<int&>(nullptr);
    static_assert(std::same_as<std::ranges::range_reference_t<decltype(pointers)>, int*>);
    auto const found = std::ranges::to<std::vector>(pointers);
    BOOST_TEST(found.size() == 3U);
    BOOST_TEST(found[0] == nullptr);
    BOOST_TEST(static_cast<void*>(found[1]) ==
               static_cast<void*>(d.at("names/name#1"_loc).payload().data()));
    BOOST_TEST(*found[1] == 42);
    BOOST_TEST(found[2] == nullptr);
}

BOOST_AUTO_TEST_CASE(const_trees_give_const_borrows) {
    auto const d = make_names();
    auto names = d.children("names"_loc) | std::views::values | bq::views::as<std::string_view>;
    BOOST_TEST((std::ranges::to<std::vector>(names)) ==
                   (std::vector<std::string_view>{"ada", "grace", "x1"}),
               boost::test_tools::per_element());
    using const_trees = decltype(d.children("names"_loc) | std::views::values);
    static_assert(pipeable<const_trees, decltype(bq::views::as<int const&>)>);
    static_assert(!pipeable<const_trees, decltype(bq::views::as<int&>)>);
}

BOOST_AUTO_TEST_SUITE_END()
