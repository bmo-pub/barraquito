#include <bq/doc.hpp>
#include <bq/make_tree.hpp>
#include <bq/path.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <concepts>
#include <expected>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace app {

struct number {
    int value = 0;

    friend bool operator==(number const&, number const&) = default;
};

template <bq::test::tree_of<number> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    if (value < 0) {
        return std::unexpected(bq::conversion_failure{bq::conversion_reason::out_of_range});
    }
    target.payload().value = value;
    return {};
}

template <bq::test::tree_of<number> Tree>
auto encode_tree(Tree& target, std::vector<int> const& values)
    -> std::expected<void, bq::conversion_failure> {
    target.payload().value = 0;
    for (int value : values) {
        target.payload().value += value;
    }
    return {};
}

template <bq::test::tree_of<number> Tree>
auto encode_tree(Tree& target, std::initializer_list<int> values)
    -> std::expected<void, bq::conversion_failure> {
    return encode_tree(target, std::vector<int>(values));
}

} // namespace app

namespace {

using namespace bq::literals;
using namespace std::string_view_literals;

using bq::test::fails_with;
using bq::test::keys_of;
using bq::test::no_default;

using number_tree = bq::assoc_tree<std::string, app::number>;
using number_map = bq::tree<app::number, bq::test::string_map>;
using number_list = bq::tree<app::number>;
using owner_tree = bq::tree<std::unique_ptr<int>>;
using fixed_tree = bq::assoc_tree<std::string, no_default>;
using labelled_tree = bq::tree<std::string, bq::test::string_map>;

template <class Tree, class... Args>
concept describable = std::constructible_from<bq::detail::tree_init_operation<Tree>, Args...>;

template <class Tree>
using operations = std::initializer_list<bq::detail::tree_init_operation<Tree>>;

int number_at(auto const& tree, auto const& path) {
    return tree.at(path).payload().value;
}

} // namespace

BOOST_AUTO_TEST_SUITE(make_tree)

BOOST_AUTO_TEST_CASE(bare_keys_append_entries_in_source_order) {
    auto const tree = bq::make_tree<number_tree>({
        {"name", 1},
        {"item", 2},
        {"item", 3},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"name", "item", "item"}));
    BOOST_TEST(number_at(tree, bq::nth("item"sv, 0)) == 2);
    BOOST_TEST(number_at(tree, bq::nth("item"sv, 1)) == 3);
}

BOOST_AUTO_TEST_CASE(repeated_locators_update_one_entry_and_the_later_write_wins) {
    auto const tree = bq::make_tree<number_tree>({
        {"server"_loc, 1},
        {"server"_loc, 2},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"server"}));
    BOOST_TEST(number_at(tree, "server"_loc) == 2);
}

BOOST_AUTO_TEST_CASE(bare_text_is_one_key_and_locator_text_navigates) {
    auto const tree = bq::make_tree<number_tree>({
        {"a/b", 1},
        {"c/d"_loc, 2},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"a/b", "c"}));
    BOOST_TEST(number_at(tree, bq::single("a/b"sv)) == 1);
    BOOST_TEST(number_at(tree, bq::single("c"sv) / bq::single("d"sv)) == 2);
}

BOOST_AUTO_TEST_CASE(owned_and_borrowed_keys_are_appended) {
    std::string const owned = "owned";
    std::string moved = "moved";
    auto const tree = bq::make_tree<number_tree>({
        {owned, 1},
        {std::move(moved), 2},
        {"view"sv, 3},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"owned", "moved", "view"}));
}

BOOST_AUTO_TEST_CASE(nested_descriptions_resolve_their_selector_once) {
    auto const tree = bq::make_tree<number_tree>({
        {"server", {
            {"host", 1},
            {"port", 8080},
        }},
        {"server", {
            {"host", 2},
            {"port", 8081},
        }},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"server", "server"}));
    for (std::size_t index : {0u, 1u}) {
        auto const& server = tree.at(bq::nth("server"sv, index));
        BOOST_TEST(keys_of(server.children()) == (std::vector<std::string>{"host", "port"}));
        BOOST_TEST(number_at(server, "host"_loc) == static_cast<int>(index + 1));
        BOOST_TEST(number_at(server, "port"_loc) == static_cast<int>(8080 + index));
    }
}

BOOST_AUTO_TEST_CASE(nested_locator_descriptions_preserve_unmentioned_content) {
    auto const tree = bq::make_tree<number_tree>({
        {"server"_loc, {
            {"host"_loc, 1},
            {"port"_loc, 8080},
        }},
        {"server"_loc, {
            {"port"_loc, 9090},
        }},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"server"}));
    BOOST_TEST(number_at(tree, "server/host"_loc) == 1);
    BOOST_TEST(number_at(tree, "server/port"_loc) == 9090);
}

BOOST_AUTO_TEST_CASE(nested_descriptions_work_with_append_self_and_explicit_paths) {
    auto const tree = bq::make_tree<number_tree>({
        {bq::self, {
            {bq::self, 7},
            {bq::append("items"sv), {
                {bq::append("item"sv), 1},
                {bq::append("item"sv), 2},
            }},
        }},
        {bq::single("deep"sv) / bq::single("er"sv), {
            {"leaf", 3},
        }},
    });

    BOOST_TEST(tree.payload().value == 7);
    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"items", "deep"}));
    BOOST_TEST(keys_of(tree.at("items"_loc).children()) ==
               (std::vector<std::string>{"item", "item"}));
    BOOST_TEST(number_at(tree, "deep/er/leaf"_loc) == 3);
}

BOOST_AUTO_TEST_CASE(selector_only_operations_create_without_writing) {
    auto tree = bq::make_tree<number_tree>({
        {"a"},
        {"b", {}},
        {"c"_loc},
        {"c"_loc, {}},
    });

    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"a", "b", "c"}));
    for (auto const& [key, child] : tree.children()) {
        BOOST_TEST(child.payload().value == 0);
        BOOST_TEST(child.children().empty());
    }
}

BOOST_AUTO_TEST_CASE(an_empty_description_builds_a_default_tree) {
    BOOST_TEST((bq::make_tree<number_tree>({}) == number_tree()));
    BOOST_TEST((bq::make_tree<number_tree>({{bq::self}}) == number_tree()));
}

BOOST_AUTO_TEST_CASE(self_writes_the_root_payload) {
    auto const doc = bq::make_tree<bq::doc>({
        {bq::self, "configuration"},
        {"name", "barraquito"},
    });

    BOOST_TEST(doc.as<std::string>(bq::self) == "configuration");
    BOOST_TEST(doc.as<std::string>("name"_loc) == "barraquito");
}

BOOST_AUTO_TEST_CASE(a_tree_value_replaces_payload_and_children) {
    auto const replacement = bq::make_doc({{bq::self, 10}, {"new", 20}});
    auto const doc = bq::make_doc({
        {"a", {{"old", 1}}},
        {"a"_loc, replacement},
        {"b", bq::doc(replacement)},
    });

    BOOST_TEST(keys_of(doc.children()) == (std::vector<std::string>{"a", "b"}));
    BOOST_TEST((doc.at("a"_loc) == replacement));
    BOOST_TEST((doc.at("b"_loc) == replacement));
}

BOOST_AUTO_TEST_CASE(a_value_keeps_the_children_of_its_target) {
    auto const doc = bq::make_doc({
        {"a"_loc, {{"old", 1}}},
        {"a"_loc, 10},
    });

    BOOST_TEST(doc.as<int>("a"_loc) == 10);
    BOOST_TEST(doc.as<int>("a/old"_loc) == 1);
}

BOOST_AUTO_TEST_CASE(optionals_and_tree_pointers_write_only_when_present) {
    auto const defaults = bq::make_doc({{"tls", {{bq::self, 10}, {"on", 1}}}});
    bq::doc const* const absent = nullptr;

    auto const doc = bq::make_doc({
        {"engaged", std::optional<int>(5)},
        {"absent", std::optional<int>()},
        {"pointer", defaults.find("tls"_loc)},
        {"null", absent},
    });

    BOOST_TEST(keys_of(doc.children()) == (std::vector<std::string>{"engaged", "pointer"}));
    BOOST_TEST(doc.as<int>("engaged"_loc) == 5);
    BOOST_TEST((doc.at("pointer"_loc) == defaults.at("tls"_loc)));
}

BOOST_AUTO_TEST_CASE(values_keep_their_value_category) {
    owner_tree replacement(std::make_unique<int>(2));
    std::optional<owner_tree> engaged(std::make_unique<int>(3));

    auto const tree = bq::make_tree<owner_tree>({
        {bq::append(), std::move(replacement)},
        {bq::append(), std::move(engaged)},
    });

    BOOST_TEST(*tree.at(bq::nth(0)).payload() == 2);
    BOOST_TEST(*tree.at(bq::nth(1)).payload() == 3);
    BOOST_TEST(!replacement.payload());
    BOOST_TEST(!engaged->payload());
    static_assert(!describable<owner_tree, bq::append_segment<>, owner_tree&>);
}

BOOST_AUTO_TEST_CASE(typed_brace_values_are_values) {
    auto const tree = bq::make_tree<number_tree>({
        {"vector", std::vector<int>{1, 2, 3}},
        {"list", std::initializer_list<int>{4, 5}},
    });
    BOOST_TEST(number_at(tree, "vector"_loc) == 6);
    BOOST_TEST(number_at(tree, "list"_loc) == 9);
}

BOOST_AUTO_TEST_CASE(standard_maps_reject_a_duplicate_append) {
    auto const tree = bq::make_tree<number_map>({{"a", 1}, {"b", {{"c", 2}}}});
    BOOST_TEST(number_at(tree, bq::any("a"sv)) == 1);
    BOOST_TEST(number_at(tree, bq::any("b"sv) / bq::any("c"sv)) == 2);

    BOOST_TEST(fails_with([] { (void)bq::make_tree<number_map>({{"a", 1}, {"a", 2}}); }, 0,
                          bq::resolution_errc::exists));
}

BOOST_AUTO_TEST_CASE(sequences_accept_only_a_keyless_append) {
    auto const tree = bq::make_tree<number_list>({
        {bq::append(), 1},
        {bq::append(), {{bq::append(), 2}}},
    });
    BOOST_TEST(number_at(tree, bq::nth(0)) == 1);
    BOOST_TEST(number_at(tree, bq::nth(1) / bq::nth(0)) == 2);

    static_assert(!describable<number_list, char const (&)[2], int>);
    static_assert(!describable<number_list, std::string, operations<number_list>>);
    static_assert(describable<number_list, bq::append_segment<>, int>);
}

BOOST_AUTO_TEST_CASE(selectors_accepted_by_composition_are_accepted) {
    static_assert(describable<bq::doc, bq::any_segment<std::string_view>, int>);
    static_assert(describable<bq::doc, bq::nth_segment, operations<bq::doc>>);
    auto const tree = bq::make_tree<number_tree>({
        {bq::any("a"sv), 1},
        {bq::any("a"sv), {{"b", 2}}},
    });
    BOOST_TEST(keys_of(tree.children()) == (std::vector<std::string>{"a"}));
    BOOST_TEST(number_at(tree, "a"_loc) == 1);
    BOOST_TEST(number_at(tree, "a/b"_loc) == 2);
    BOOST_TEST(fails_with([] { (void)bq::make_tree<number_tree>({{bq::nth(0), 1}}); }, 0,
                          bq::resolution_errc::out_of_range));
}

BOOST_AUTO_TEST_CASE(paths_that_cannot_create_and_unsupported_values_are_rejected) {
    static_assert(!describable<number_map, bq::nth_segment, int>);
    static_assert(!describable<number_map, bq::nth_segment, operations<number_map>>);
    static_assert(!describable<number_map, bq::nth_segment>);
    static_assert(!describable<bq::doc, bq::path<>, labelled_tree>);
    static_assert(!describable<bq::doc, char const (&)[2], std::vector<int>>);
    static_assert(!describable<bq::doc, int, int>);
    static_assert(describable<bq::doc, char const (&)[2]>);
    static_assert(!std::convertible_to<char const (&)[2], bq::detail::tree_init_operation<bq::doc>>);
    static_assert(!describable<fixed_tree, char const (&)[2], fixed_tree>);
    static_assert(describable<fixed_tree, bq::path<>, fixed_tree>);
}

BOOST_AUTO_TEST_CASE(make_doc_matches_make_tree_of_doc) {
    static_assert(std::is_same_v<decltype(bq::make_doc({})), bq::doc>);
    auto const doc = bq::make_doc({
        {"server", {{"host", "localhost"}, {"port", 8080}}},
        {"server", {{"host", "backup"}, {"port", 8081}}},
        {bq::self, ""},
    });
    auto const generic = bq::make_tree<bq::doc>({
        {"server", {{"host", "localhost"}, {"port", 8080}}},
        {"server", {{"host", "backup"}, {"port", 8081}}},
        {bq::self, ""},
    });

    bq::doc fluent;
    fluent(bq::append("server"sv), bq::doc{}("host"_loc, "localhost")("port"_loc, 8080))(
        bq::append("server"sv), bq::doc{}("host"_loc, "backup")("port"_loc, 8081))(bq::self, "");

    BOOST_TEST((doc == generic));
    BOOST_TEST((doc == fluent));
}

BOOST_AUTO_TEST_CASE(pmr_documents_allocate_through_the_supplied_resource) {
    bq::test::counting_resource arena;
    auto const long_key = bq::test::long_text('k');
    auto const doc =
        bq::make_tree<bq::pmr::doc>(std::pmr::polymorphic_allocator<>(&arena),
                                    {
                                        {bq::self, bq::test::long_text('p')},
                                        {std::string_view(long_key),
                                         {
                                             {std::string_view(long_key), bq::test::long_text('v')},
                                         }},
                                    });

    BOOST_TEST(doc.get_allocator().resource() == &arena);
    BOOST_TEST(doc.payload().get_allocator().resource() == &arena);
    auto const& [child_key, child] = doc.children()[0];
    BOOST_TEST(child_key.get_allocator().resource() == &arena);
    auto const& [grandchild_key, grandchild] = child.children()[0];
    BOOST_TEST(grandchild_key.get_allocator().resource() == &arena);
    BOOST_TEST(grandchild.payload().get_allocator().resource() == &arena);
    BOOST_TEST(grandchild.as<std::string>(bq::self) == bq::test::long_text('v'));
    BOOST_TEST(arena.allocations.size() > 0u);
}

BOOST_AUTO_TEST_CASE(failures_propagate_and_discard_the_partial_tree) {
    bq::test::counting_resource arena;
    BOOST_CHECK_THROW((void)bq::make_tree<number_tree>({{"a", 1}, {"b", -1}}),
                      bq::conversion_error);

    BOOST_CHECK_THROW((void)bq::make_tree<bq::pmr::doc>(std::pmr::polymorphic_allocator<>(&arena),
                                                        {
                                                            {"a", bq::test::long_text('v')},
                                                            {"a"_loc, {{"x"}}},
                                                            {"a", 1},
                                                            {"a"_loc, 2},
                                                        }),
                      bq::resolution_error);
    BOOST_TEST(arena.allocations.size() > 0u);
    BOOST_TEST(arena.live() == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
