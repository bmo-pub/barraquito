#include <bq/doc.hpp>
#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/path.hpp>
#include <bq/segment/any.hpp>
#include <bq/traversal.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

namespace {

using namespace std::string_view_literals;

using selecting_segment =
    std::variant<bq::single_segment<std::string_view>, bq::any_segment<std::string_view>,
                 bq::nth_segment, bq::nth_key_segment<std::string_view>>;
using selecting_path = bq::traversal::walk_path<selecting_segment>;

selecting_path walk(std::vector<selecting_segment> segments) {
    return selecting_path(std::move(segments));
}

using string_view_dynamic_path = bq::dynamic_path<std::string_view>;

string_view_dynamic_path
dynamic_path_of(std::vector<bq::dynamic_segment<std::string_view>> segments) {
    return string_view_dynamic_path(std::move(segments));
}

bq::doc valued(int value) {
    bq::doc doc;
    doc.put(value);
    return doc;
}

// root
// ├─ item
// │  └─ v = 1
// ├─ other = 2
// └─ item
//    ├─ v = 3
//    └─ v = 4
bq::doc make_repeated() {
    bq::doc doc;
    doc(bq::append("item"))(bq::nth("item", 0) / bq::append("v"), 1)(bq::append("other"), 2);
    doc(bq::append("item"))(bq::nth("item", 1) / bq::append("v"), 3);
    doc(bq::nth("item", 1) / bq::append("v"), 4);
    return doc;
}

std::string encoded(bq::doc const& document) {
    std::vector<std::byte> out;
    auto const result = bq::bqd.write(
        document, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel));
    BOOST_TEST_REQUIRE(result.has_value());
    return {reinterpret_cast<char const*>(out.data()), out.size()};
}

template <class T>
using string_ordered_map = bq::ordered_map<std::string, T>;

using unique_key_tree = bq::tree<int, string_ordered_map>;

template <class Tree, class Path>
concept resolves_at = requires(Tree& tree, Path const& p) { tree.at(p); };

template <class Tree, class Path>
concept erases_at = requires(Tree& tree, Path const& p) { tree.erase(p); };

using index_path = bq::traversal::walk_path<std::variant<bq::nth_segment>>;

static_assert(resolves_at<bq::doc, selecting_path> && resolves_at<bq::doc const, selecting_path>);
static_assert(resolves_at<bq::pmr::doc, selecting_path> && erases_at<bq::doc, selecting_path>);
static_assert(resolves_at<bq::doc_view, selecting_path> &&
              resolves_at<bq::doc_view_node const, selecting_path>);
static_assert(resolves_at<bq::test::list_tree, index_path>);
static_assert(!resolves_at<bq::test::list_tree, selecting_path> &&
              !erases_at<bq::test::list_tree, selecting_path>);

template <class Tree, class Path>
concept subscripts_at = requires(Tree& tree, Path const& p) { tree[p]; };

template <class Tree, class Path>
concept puts_at = requires(Tree& tree, Path const& p) {
    tree.put(p, 1);
    tree(p, 1);
};

template <class... Alternatives>
using variant_walk_path = bq::traversal::walk_path<std::variant<Alternatives...>>;
using appending_path =
    variant_walk_path<bq::single_segment<std::string_view>, bq::append_segment<std::string_view>>;
using prepending_path =
    variant_walk_path<bq::single_segment<std::string_view>, bq::prepend_segment<std::string_view>>;

static_assert(resolves_at<bq::doc const, string_view_dynamic_path> &&
              resolves_at<bq::doc_view, string_view_dynamic_path> &&
              resolves_at<bq::pmr::doc, string_view_dynamic_path> &&
              erases_at<bq::doc, string_view_dynamic_path>);
static_assert(subscripts_at<bq::doc, string_view_dynamic_path> &&
              puts_at<bq::doc, string_view_dynamic_path> &&
              subscripts_at<bq::pmr::doc, string_view_dynamic_path>);
static_assert(!subscripts_at<bq::doc const, string_view_dynamic_path> &&
              !subscripts_at<bq::doc_view, string_view_dynamic_path>);
static_assert(resolves_at<bq::test::map_tree, prepending_path> &&
              subscripts_at<bq::test::map_tree, appending_path> &&
              !subscripts_at<bq::test::map_tree, prepending_path>);

} // namespace

BOOST_AUTO_TEST_SUITE(dynamic_path)

BOOST_AUTO_TEST_CASE(at_with_a_variant_walk_path_selects_the_entry_of_the_equal_typed_path) {
    auto const doc = make_repeated();
    auto const p = walk({bq::nth("item"sv, 1), bq::nth(1)});
    BOOST_TEST(&doc.at(p) == &doc.at(bq::nth("item", 1) / bq::nth(1)));
    BOOST_TEST(doc.at(p).as<int>() == 4);
}

BOOST_AUTO_TEST_CASE(find_with_a_variant_walk_path_returns_the_entry_or_null) {
    auto doc = make_repeated();
    BOOST_TEST(doc.find(walk({bq::any("item"sv), bq::single("v"sv)})) ==
               doc.find(bq::any("item") / bq::single("v")));
    BOOST_TEST(doc.find(walk({bq::any("item"sv), bq::single("v"sv)}))->as<int>() == 1);
    BOOST_TEST(doc.find(walk({bq::single("item"sv)})) == nullptr);
    BOOST_TEST(doc.find(walk({bq::nth(7)})) == nullptr);
}

BOOST_AUTO_TEST_CASE(erase_with_a_variant_walk_path_removes_the_entry_of_the_equal_typed_path) {
    auto dynamic_doc = make_repeated();
    auto typed_doc = make_repeated();
    BOOST_TEST(dynamic_doc.erase(walk({bq::nth("item"sv, 1), bq::nth("v"sv, 0)})));
    BOOST_TEST(typed_doc.erase(bq::nth("item", 1) / bq::nth("v", 0)));
    BOOST_TEST((dynamic_doc == typed_doc));
    BOOST_TEST(dynamic_doc.at(bq::nth("item", 1) / bq::single("v")).as<int>() == 4);
}

BOOST_AUTO_TEST_CASE(erase_with_a_variant_walk_path_that_misses_returns_false) {
    auto doc = make_repeated();
    auto const copy = doc;
    BOOST_TEST(!doc.erase(walk({bq::single("item"sv)})));
    BOOST_TEST(!doc.erase(walk({bq::nth("item"sv, 0), bq::single("missing"sv)})));
    BOOST_TEST(!doc.erase(walk({})));
    BOOST_TEST((doc == copy));
}

BOOST_AUTO_TEST_CASE(
    at_with_a_variant_walk_path_fails_with_the_reason_and_depth_of_the_typed_path) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto const doc = make_repeated();
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(bq::single("item")); }, 0,
                          resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(walk({bq::single("item"sv)})); }, 0,
                          resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(bq::nth("item", 0) / bq::any("w")); }, 1,
                          resolution_errc::missing));
    BOOST_TEST(
        fails_with([&] { std::ignore = doc.at(walk({bq::nth("item"sv, 0), bq::any("w"sv)})); }, 1,
                   resolution_errc::missing));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(bq::nth(0) / bq::nth(0) / bq::nth(3)); }, 2,
                          resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(walk({bq::nth(0), bq::nth(0), bq::nth(3)})); },
                          2, resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(walk({bq::nth(1), bq::nth("v"sv, 0)})); }, 1,
                          resolution_errc::missing));
}

BOOST_AUTO_TEST_CASE(a_variant_walk_path_composes_with_typed_segments_at_logical_depth) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto doc = make_repeated();
    BOOST_TEST(&doc.at(walk({bq::nth("item"sv, 1)}) / bq::nth("v", 1)) ==
               &doc.at(bq::nth("item", 1) / bq::nth("v", 1)));
    BOOST_TEST(&doc.at(bq::nth("item", 1) / walk({bq::nth("v"sv, 0)})) ==
               &doc.at(bq::nth("item", 1) / bq::nth("v", 0)));
    BOOST_TEST(fails_with(
        [&] { std::ignore = doc.at(bq::nth("item", 1) / walk({bq::nth(0), bq::single("x"sv)})); },
        2, resolution_errc::missing));
    BOOST_TEST(fails_with(
        [&] { std::ignore = doc.at(walk({bq::nth("item"sv, 1), bq::nth(0)}) / bq::nth(0)); }, 2,
        resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { std::ignore = doc.at(walk({bq::nth("item"sv, 1)}) / bq::single("v")); }, 1,
                   resolution_errc::ambiguous));
    BOOST_TEST(doc.erase(bq::nth("item", 1) / walk({bq::nth("v"sv, 1)})));
    BOOST_TEST(doc.at(bq::nth("item", 1) / bq::single("v")).as<int>() == 3);
}

BOOST_AUTO_TEST_CASE(a_pmr_document_resolves_a_variant_walk_path) {
    std::pmr::monotonic_buffer_resource resource;
    bq::pmr::doc doc(&resource);
    doc(bq::append("item"), 1)(bq::append("item"), 2);
    BOOST_TEST(doc.at(walk({bq::nth("item"sv, 1)})).as<int>() == 2);
    BOOST_TEST(doc.find(walk({bq::single("item"sv)})) == nullptr);
    BOOST_TEST(doc.erase(walk({bq::nth(0)})));
    BOOST_TEST(doc.at(walk({bq::single("item"sv)})).as<int>() == 2);
}

BOOST_AUTO_TEST_CASE(a_doc_view_resolves_a_variant_walk_path_for_read_operations) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto const owning = make_repeated();
    auto const input = encoded(owning);
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    auto const p = walk({bq::nth("item"sv, 1), bq::nth(1)});
    BOOST_TEST((bq::doc(view->at(p)) == owning.at(p)));
    BOOST_TEST(view->find(walk({bq::any("other"sv)})) == &view->at(bq::nth(1)));
    BOOST_TEST(view->find(walk({bq::single("item"sv)})) == nullptr);
    BOOST_TEST(fails_with([&] { std::ignore = view->at(walk({bq::nth(0), bq::nth(1)})); }, 1,
                          resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE(a_doc_view_fails_through_a_creating_segment_with_creation_not_allowed) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto const input = encoded(make_repeated());
    auto view = bq::bqd.view(input);
    BOOST_TEST_REQUIRE(view.has_value());
    BOOST_TEST(fails_with([&] { std::ignore = view->at(dynamic_path_of({bq::append("item"sv)})); },
                          0, resolution_errc::creation_not_allowed));
    BOOST_TEST(fails_with(
        [&] { std::ignore = view->at(dynamic_path_of({bq::nth("item"sv, 1), bq::prepend()})); }, 1,
        resolution_errc::creation_not_allowed));
    BOOST_TEST(view->find(dynamic_path_of({bq::prepend("other"sv)})) == nullptr);
    BOOST_TEST(view->find(dynamic_path_of({bq::nth(0), bq::append("v"sv)})) == nullptr);
    BOOST_TEST(view->find(dynamic_path_of({bq::nth(0), bq::single("v"sv)})) != nullptr);
}

BOOST_AUTO_TEST_CASE(a_resolution_error_names_the_creation_not_allowed_reason) {
    BOOST_TEST(
        std::string(bq::resolution_error(1, bq::resolution_errc::creation_not_allowed).what()) ==
        "bq::resolution_error: creation_not_allowed at depth 1");
}

BOOST_AUTO_TEST_CASE(at_through_a_creating_segment_fails_with_creation_not_allowed) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto const doc = make_repeated();
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(dynamic_path_of({bq::append("item"sv)})); }, 0,
                          resolution_errc::creation_not_allowed));
    BOOST_TEST(fails_with([&] { std::ignore = doc.at(dynamic_path_of({bq::prepend()})); }, 0,
                          resolution_errc::creation_not_allowed));
    BOOST_TEST(fails_with(
        [&] {
            std::ignore = doc.at(dynamic_path_of({bq::nth("item"sv, 1), bq::nth(0), bq::append()}));
        },
        2, resolution_errc::creation_not_allowed));
    BOOST_TEST(fails_with(
        [&] { std::ignore = doc.at(bq::nth("item", 1) / dynamic_path_of({bq::prepend("v"sv)})); },
        1, resolution_errc::creation_not_allowed));
}

BOOST_AUTO_TEST_CASE(find_through_a_creating_segment_returns_null) {
    auto doc = make_repeated();
    BOOST_TEST(doc.find(dynamic_path_of({bq::prepend("item"sv)})) == nullptr);
    BOOST_TEST(doc.find(dynamic_path_of({bq::nth("item"sv, 0), bq::append("v"sv)})) == nullptr);
    BOOST_TEST(doc.find(dynamic_path_of({bq::nth("item"sv, 0), bq::single("v"sv)}))->as<int>() ==
               1);
    BOOST_TEST(doc.as<int>(dynamic_path_of({bq::nth(0), bq::append()}), -1) == -1);
}

BOOST_AUTO_TEST_CASE(erase_through_a_creating_segment_returns_false_and_keeps_the_document) {
    auto doc = make_repeated();
    auto const copy = doc;
    BOOST_TEST(!doc.erase(dynamic_path_of({bq::append("item"sv)})));
    BOOST_TEST(!doc.erase(dynamic_path_of({bq::nth("item"sv, 1), bq::prepend()})));
    BOOST_TEST(!doc.erase(dynamic_path_of({bq::append(), bq::single("v"sv)})));
    BOOST_TEST((doc == copy));
}

BOOST_AUTO_TEST_CASE(subscript_through_a_dynamic_path_creates_as_the_equal_typed_path) {
    auto dynamic_doc = make_repeated();
    auto typed_doc = make_repeated();
    dynamic_doc[dynamic_path_of({bq::nth("item"sv, 1), bq::append("w"sv), bq::single("x"sv)})] =
        valued(5);
    typed_doc[bq::nth("item", 1) / bq::append("w") / bq::single("x")] = valued(5);
    dynamic_doc[dynamic_path_of({bq::prepend(), bq::any("y"sv)})];
    typed_doc[bq::prepend() / bq::any("y")];
    BOOST_TEST((dynamic_doc == typed_doc));
    auto& existing = dynamic_doc[dynamic_path_of({bq::nth("item"sv, 0), bq::single("v"sv)})];
    BOOST_TEST(&existing == &dynamic_doc.at(bq::nth("item", 0) / bq::single("v")));
    BOOST_TEST((dynamic_doc == typed_doc));
}

BOOST_AUTO_TEST_CASE(put_and_call_through_a_dynamic_path_create_as_the_equal_typed_path) {
    using bq::operator/;
    auto dynamic_doc = make_repeated();
    auto typed_doc = make_repeated();
    dynamic_doc.put(dynamic_path_of({bq::append("n"sv), bq::append("m"sv)}), 7);
    typed_doc.put(bq::append("n") / bq::append("m"), 7);
    dynamic_doc(dynamic_path_of({bq::single("other"sv)}), 8)(dynamic_path_of({bq::prepend("p"sv)}),
                                                             valued(9));
    typed_doc(bq::single("other"), 8)(bq::prepend("p"), valued(9));
    dynamic_doc(dynamic_path_of({bq::any("q"sv)}),
                std::optional<int>{})(dynamic_path_of({bq::append()}));
    typed_doc(bq::any("q"), std::optional<int>{})(bq::append());
    BOOST_TEST((dynamic_doc == typed_doc));
    BOOST_TEST(dynamic_doc.at(bq::single("n") / bq::single("m")).as<int>() == 7);
}

BOOST_AUTO_TEST_CASE(creation_through_a_dynamic_path_fails_as_the_typed_path_and_keeps_the_prefix) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto dynamic_doc = make_repeated();
    auto typed_doc = make_repeated();
    BOOST_TEST(
        fails_with([&] { dynamic_doc[dynamic_path_of({bq::single("item"sv), bq::append()})]; }, 0,
                   resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { typed_doc[bq::single("item") / bq::append()]; }, 0,
                          resolution_errc::ambiguous));
    BOOST_TEST(fails_with(
        [&] {
            dynamic_doc.put(dynamic_path_of({bq::append("n"sv), bq::single("m"sv), bq::nth(2)}), 1);
        },
        2, resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { typed_doc.put(bq::append("n") / bq::single("m") / bq::nth(2), 1); },
                          2, resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { dynamic_doc(dynamic_path_of({bq::prepend(), bq::nth("k"sv, 0)}), 1); }, 1,
                   resolution_errc::missing));
    BOOST_TEST(fails_with([&] { typed_doc(bq::prepend() / bq::nth("k", 0), 1); }, 1,
                          resolution_errc::missing));
    BOOST_TEST((dynamic_doc == typed_doc));
    BOOST_TEST(dynamic_doc.find(bq::single("n") / bq::single("m")) != nullptr);
}

BOOST_AUTO_TEST_CASE(creation_at_an_existing_unique_key_fails_with_exists_as_the_typed_path) {
    using bq::operator/;
    using bq::resolution_errc;
    using bq::test::fails_with;
    unique_key_tree dynamic_root(0);
    unique_key_tree typed_root(0);
    dynamic_root[dynamic_path_of({bq::append("net"sv), bq::append("port"sv)})].payload() = 80;
    typed_root[bq::append("net") / bq::append("port")].payload() = 80;
    BOOST_TEST(fails_with([&] { dynamic_root[dynamic_path_of({bq::prepend("net"sv)})]; }, 0,
                          resolution_errc::exists));
    BOOST_TEST(fails_with([&] { typed_root[bq::prepend("net")]; }, 0, resolution_errc::exists));
    BOOST_TEST(fails_with(
        [&] { dynamic_root[dynamic_path_of({bq::single("net"sv), bq::prepend("port"sv)})]; }, 1,
        resolution_errc::exists));
    BOOST_TEST(fails_with([&] { typed_root[bq::single("net") / bq::prepend("port")]; }, 1,
                          resolution_errc::exists));
    dynamic_root[dynamic_path_of({bq::single("net"sv), bq::append("host"sv)})];
    typed_root[bq::single("net") / bq::append("host")];
    BOOST_TEST((dynamic_root == typed_root));
    BOOST_TEST(dynamic_root.at(dynamic_path_of({bq::any("net"sv), bq::nth(1)})).payload() == 0);
}

BOOST_AUTO_TEST_CASE(a_dynamic_path_composes_with_typed_segments_for_creating_operations) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    auto dynamic_doc = make_repeated();
    auto typed_doc = make_repeated();
    dynamic_doc[dynamic_path_of({bq::nth("item"sv, 1), bq::append("w"sv)}) / bq::single("x")];
    typed_doc[bq::nth("item", 1) / bq::append("w") / bq::single("x")];
    dynamic_doc.put(bq::any("other") / dynamic_path_of({bq::prepend("a"sv), bq::append()}), 6);
    typed_doc.put(bq::any("other") / bq::prepend("a") / bq::append(), 6);
    dynamic_doc(bq::append("z") / dynamic_path_of({bq::single("y"sv)}) / bq::append("x"), 7);
    typed_doc(bq::append("z") / bq::single("y") / bq::append("x"), 7);
    BOOST_TEST((dynamic_doc == typed_doc));
    BOOST_TEST(fails_with(
        [&] { dynamic_doc[bq::append("n") / dynamic_path_of({bq::append(), bq::nth(1)})]; }, 2,
        resolution_errc::out_of_range));
    BOOST_TEST(fails_with(
        [&] {
            dynamic_doc[dynamic_path_of({bq::append("n"sv), bq::nth("k"sv, 0)}) / bq::append()];
        },
        1, resolution_errc::missing));
    BOOST_TEST(dynamic_doc.find(bq::nth("n", 0) / bq::single("")) != nullptr);
    BOOST_TEST(dynamic_doc.find(bq::nth("n", 1)) != nullptr);
}

BOOST_AUTO_TEST_CASE(a_pmr_document_creates_through_a_dynamic_path_with_its_resource) {
    using bq::resolution_errc;
    using bq::test::fails_with;
    std::pmr::monotonic_buffer_resource resource;
    bq::pmr::doc doc(&resource);
    doc.put(dynamic_path_of({bq::append("net"sv), bq::append("port"sv)}), 80);
    doc(dynamic_path_of({bq::single("net"sv), bq::prepend("host"sv)}), 1);
    BOOST_TEST(doc.at(bq::single("net") / bq::nth(0)).as<int>() == 1);
    BOOST_TEST(doc.at(dynamic_path_of({bq::any("net"sv), bq::single("port"sv)})).as<int>() == 80);
    BOOST_TEST(doc.at(bq::single("net")).get_allocator().resource() == &resource);
    BOOST_TEST(fails_with(
        [&] { std::ignore = doc.at(dynamic_path_of({bq::single("net"sv), bq::append()})); }, 1,
        resolution_errc::creation_not_allowed));
    BOOST_TEST(!doc.erase(dynamic_path_of({bq::prepend()})));
}

BOOST_AUTO_TEST_SUITE_END()
