#include <bq/doc.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace app {

using bq::test::tree_of;

struct label {
    std::string text;

    friend bool operator==(label const&, label const&) = default;
};

template <tree_of<label> Target, tree_of<label> Tree>
auto encode_tree(Target& target, Tree const& source)
    -> std::expected<void, bq::conversion_failure> {
    target.payload().text = "encoded " + source.payload().text;
    return {};
}

struct counter {
    int value = 0;
};

template <tree_of<counter> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    if (value < 0) {
        return std::unexpected(bq::conversion_failure{bq::conversion_reason::out_of_range});
    }
    target.payload().value = value;
    return {};
}

struct note {
    std::string text;

    friend bool operator==(note const&, note const&) = default;
};

template <tree_of<note> Tree>
auto encode_tree(Tree& target, int value) -> std::expected<void, bq::conversion_failure> {
    target.payload().text = "int " + std::to_string(value);
    return {};
}

template <tree_of<note> Tree>
auto encode_tree(Tree& target, std::optional<int> const&)
    -> std::expected<void, bq::conversion_failure> {
    target.payload().text = "optional";
    return {};
}

template <tree_of<note> Target, tree_of<note> Tree>
auto encode_tree(Target& target, Tree const*) -> std::expected<void, bq::conversion_failure> {
    target.payload().text = "pointer";
    return {};
}

} // namespace app

namespace {

using namespace std::string_view_literals;

using bq::test::fails_with;
using bq::test::keys_of;
using bq::test::no_default;

using labelled_tree = bq::tree<app::label, bq::test::string_map>;

template <class Tree, class... Args>
concept composable =
    requires(Tree&& tree, Args&&... args) { std::forward<Tree>(tree)(std::forward<Args>(args)...); };

using counter_tree = bq::assoc_tree<std::string, app::counter>;

using note_tree = bq::assoc_tree<std::string, app::note>;

using bq::test::pmr_doc;

using owner_tree = bq::tree<std::unique_ptr<int>>;

using fixed_tree = bq::assoc_tree<std::string, no_default>;

labelled_tree make_labelled(std::string root, std::string child) {
    labelled_tree tree(app::label{std::move(root)});
    tree.children()["child"].payload().text = std::move(child);
    return tree;
}

} // namespace

BOOST_AUTO_TEST_SUITE(composition)

BOOST_AUTO_TEST_CASE(payload_writes_are_relative_to_the_receiver_and_return_it) {
    bq::doc root;
    auto& result = root(bq::single("name"sv), "barraquito")(bq::single("port"sv), 8080)(
        bq::locator("log/level"), "debug");
    BOOST_TEST(&result == &root);
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"name", "port", "log"}));
    BOOST_TEST(root.as<std::string>(bq::single("name"sv)) == "barraquito");
    BOOST_TEST(root.as<int>(bq::single("port"sv)) == 8080);
    BOOST_TEST(root.as<std::string>(bq::single("log"sv) / bq::single("level"sv)) == "debug");
}

BOOST_AUTO_TEST_CASE(path_only_calls_create_missing_targets_and_preserve_existing_ones) {
    bq::doc root;
    root.put(bq::single("server"sv), 1).put(bq::single("port"sv), 8080);
    auto& result = root(bq::single("server"sv))(bq::single("log"sv) / bq::single("level"sv))(
        bq::self);
    BOOST_TEST(&result == &root);
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"server", "log"}));
    BOOST_TEST(root.as<int>(bq::single("server"sv)) == 1);
    BOOST_TEST(root.as<int>(bq::single("server"sv) / bq::single("port"sv)) == 8080);
    BOOST_TEST(root.at(bq::single("log"sv) / bq::single("level"sv)).payload().empty());
}

BOOST_AUTO_TEST_CASE(nested_documents_compose_in_one_expression) {
    auto cfg = bq::doc{}
        (bq::self, "configuration")
        (bq::single("name"sv), "barraquito")
        (bq::single("server"sv), bq::doc{}
            (bq::self, "server settings")
            (bq::single("port"sv), 8080))
        (bq::append("item"sv), 1)
        (bq::append("item"sv), 2);

    BOOST_TEST(cfg.as<std::string>(bq::self) == "configuration");
    BOOST_TEST(keys_of(cfg.children()) ==
               (std::vector<std::string>{"name", "server", "item", "item"}));
    BOOST_TEST(cfg.as<std::string>(bq::single("server"sv)) == "server settings");
    BOOST_TEST(cfg.as<int>(bq::single("server"sv) / bq::single("port"sv)) == 8080);
    BOOST_TEST(cfg.as<int>(bq::nth("item"sv, 0)) == 1);
    BOOST_TEST(cfg.as<int>(bq::nth("item"sv, 1)) == 2);
}

BOOST_AUTO_TEST_CASE(a_tree_argument_replaces_payload_and_children_and_keeps_the_key) {
    bq::doc root;
    root.put(bq::single("a"sv), 1).put(bq::single("old"sv), 2);
    root.put(bq::single("b"sv), 3);
    bq::doc const replacement = bq::doc{}(bq::self, 10)(bq::single("new"sv), 20);

    root(bq::single("a"sv), replacement);

    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"a", "b"}));
    BOOST_TEST((root.at(bq::single("a"sv)) == replacement));
    BOOST_TEST(!root.find(bq::single("a"sv) / bq::single("old"sv)));
    BOOST_TEST(root.as<int>(bq::single("b"sv)) == 3);
}

BOOST_AUTO_TEST_CASE(a_value_argument_encodes_the_payload_and_keeps_the_children) {
    bq::doc root;
    root.put(bq::single("a"sv), 1).put(bq::single("old"sv), 2);

    root(bq::single("a"sv), 10);

    BOOST_TEST(root.as<int>(bq::single("a"sv)) == 10);
    BOOST_TEST(root.as<int>(bq::single("a"sv) / bq::single("old"sv)) == 2);
}

BOOST_AUTO_TEST_CASE(tree_replacement_wins_over_a_codec_and_put_keeps_using_the_codec) {
    auto const source = make_labelled("source", "source child");

    auto replaced = make_labelled("root", "kept");
    replaced(bq::any("child"), source);
    BOOST_TEST((replaced.at(bq::any("child")) == source));

    auto encoded = make_labelled("root", "kept");
    encoded.put(bq::any("child"), source);
    BOOST_TEST(encoded.at(bq::any("child")).payload().text == "encoded source");
    BOOST_TEST(encoded.at(bq::any("child")).children().empty());
}

BOOST_AUTO_TEST_CASE(calls_return_the_receiver_with_its_value_category) {
    bq::doc root;
    bq::doc const other;
    auto const name = bq::single("name"sv);
    static_assert(std::is_same_v<decltype(root(name)), bq::doc&>);
    static_assert(std::is_same_v<decltype(root(name, 1)), bq::doc&>);
    static_assert(std::is_same_v<decltype(root(name, other)), bq::doc&>);
    static_assert(std::is_same_v<decltype(bq::doc{}(name)), bq::doc&&>);
    static_assert(std::is_same_v<decltype(bq::doc{}(name, 1)), bq::doc&&>);
    static_assert(std::is_same_v<decltype(bq::doc{}(name, other)), bq::doc&&>);
}

BOOST_AUTO_TEST_CASE(later_calls_stay_relative_to_the_receiver_after_replacing_it) {
    auto root = make_labelled("root", "old");
    auto const source = make_labelled("source", "new");
    root(bq::self, source)(bq::any("extra"));
    BOOST_TEST(root.payload().text == "source");
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"child", "extra"}));
    BOOST_TEST(root.at(bq::any("child")).payload().text == "new");
}

BOOST_AUTO_TEST_CASE(tree_arguments_are_forwarded_to_assignment) {
    owner_tree root(nullptr);
    root.children().emplace_back(std::make_unique<int>(1));
    owner_tree replacement(std::make_unique<int>(2));
    root(bq::nth(0), std::move(replacement));
    BOOST_TEST(*root.at(bq::nth(0)).payload() == 2);
    BOOST_TEST(!replacement.payload());
    static_assert(!composable<owner_tree&, bq::nth_segment, owner_tree&>);
    static_assert(!composable<owner_tree&, bq::nth_segment, owner_tree const&&>);
}

BOOST_AUTO_TEST_CASE(unsupported_calls_are_constrained_out) {
    static_assert(!composable<bq::doc const&, bq::path<>>);
    static_assert(!composable<bq::doc const&, bq::path<>, int>);
    static_assert(!composable<bq::doc const&, bq::path<>, bq::doc>);
    static_assert(!composable<bq::doc&, bq::path<>, std::vector<int>>);
    static_assert(!composable<bq::doc&, char const*, int>);
    static_assert(!composable<bq::doc&, bq::path<>, labelled_tree>);
    static_assert(!composable<labelled_tree&, bq::any_segment<std::string_view>, bq::doc>);
    static_assert(!composable<bq::doc&>);
}

BOOST_AUTO_TEST_CASE(empty_path_composes_on_trees_without_a_default_payload) {
    fixed_tree root(no_default(0));
    fixed_tree const replacement(no_default(1), {{"child", fixed_tree(no_default(2))}});
    root(bq::self)(bq::self, replacement);
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"child"}));
    static_assert(!composable<fixed_tree&, bq::single_segment<std::string_view>>);
    static_assert(!composable<fixed_tree&, bq::single_segment<std::string_view>, fixed_tree>);
}

BOOST_AUTO_TEST_CASE(pmr_replacement_keeps_the_destination_resources) {
    bq::test::counting_resource source_arena;
    bq::test::counting_resource destination_arena;
    auto const long_key = bq::test::long_text('k');
    pmr_doc source(&source_arena);
    source(bq::self, bq::test::long_text('p'))(
        bq::single(std::string_view(long_key)) / bq::single(std::string_view(long_key)),
        bq::test::long_text('v'));

    pmr_doc root(&destination_arena);
    root(bq::single("server"sv), source)(bq::single("copy"sv), std::move(source));

    for (auto const* key : {"server", "copy"}) {
        auto const& replaced = root.at(bq::single(std::string_view(key)));
        BOOST_TEST(replaced.as<std::string>(bq::self) == bq::test::long_text('p'));
        BOOST_TEST(replaced.payload().get_allocator().resource() == &destination_arena);
        auto const& [child_key, child] = replaced.children()[0];
        BOOST_TEST(child_key.get_allocator().resource() == &destination_arena);
        auto const& [grandchild_key, grandchild] = child.children()[0];
        BOOST_TEST(grandchild_key.get_allocator().resource() == &destination_arena);
        BOOST_TEST(grandchild.payload().get_allocator().resource() == &destination_arena);
        BOOST_TEST(grandchild.as<std::string>(bq::self) == bq::test::long_text('v'));
    }
}

BOOST_AUTO_TEST_CASE(a_failing_call_keeps_earlier_calls_and_created_entries) {
    counter_tree root;
    BOOST_CHECK_THROW(root(bq::single("a"sv), 1)(bq::single("b"sv) / bq::single("c"sv), -1)(
                          bq::single("d"sv), 3),
                      bq::conversion_error);
    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"a", "b"}));
    BOOST_TEST(root.at(bq::single("a"sv)).payload().value == 1);
    BOOST_TEST(root.at(bq::single("b"sv) / bq::single("c"sv)).payload().value == 0);

    root(bq::append("a"sv));
    BOOST_TEST(fails_with([&] { root(bq::single("a"sv), counter_tree()); }, 0,
                          bq::resolution_errc::ambiguous));
    BOOST_TEST(bq::test::count(root.children()) == 3u);
}

BOOST_AUTO_TEST_CASE(an_engaged_optional_writes_its_value) {
    bq::doc root;
    root.put(bq::single("a"sv), 1).put(bq::single("old"sv), 2);
    std::optional<int> const value = 10;

    auto& result = root(bq::single("a"sv), value);

    BOOST_TEST(&result == &root);
    BOOST_TEST(root.as<int>(bq::single("a"sv)) == 10);
    BOOST_TEST(root.as<int>(bq::single("a"sv) / bq::single("old"sv)) == 2);
}

BOOST_AUTO_TEST_CASE(a_disengaged_optional_changes_nothing_and_returns_the_receiver) {
    bq::doc root;
    std::optional<int> const absent;

    auto& result = root(bq::single("a"sv), absent)(bq::locator("a#x"), std::optional<int>());

    BOOST_TEST(&result == &root);
    BOOST_TEST(root.children().empty());
    static_assert(std::is_same_v<decltype(bq::doc{}(bq::single("a"sv), absent)), bq::doc&&>);
}

BOOST_AUTO_TEST_CASE(an_engaged_optional_tree_replaces_the_target_and_an_rvalue_is_moved) {
    owner_tree root(nullptr);
    root.children().emplace_back(std::make_unique<int>(1));
    std::optional<owner_tree> replacement(std::make_unique<int>(2));

    root(bq::nth(0), std::move(replacement));

    BOOST_TEST(*root.at(bq::nth(0)).payload() == 2);
    BOOST_TEST(!replacement->payload());
    static_assert(!composable<owner_tree&, bq::nth_segment, std::optional<owner_tree>&>);
}

BOOST_AUTO_TEST_CASE(an_engaged_optional_reference_forwards_the_referred_object) {
    bq::doc root;
    int const value = 10;
    bq::doc const replacement = bq::doc{}(bq::self, 20)(bq::single("new"sv), 30);

    root(bq::single("a"sv), std::optional(std::cref(value)))(bq::single("b"sv),
                                                             std::optional(std::cref(replacement)));

    BOOST_TEST(root.as<int>(bq::single("a"sv)) == 10);
    BOOST_TEST((root.at(bq::single("b"sv)) == replacement));
}

BOOST_AUTO_TEST_CASE(a_tree_pointer_replaces_the_target_with_a_copy) {
    bq::doc root;
    root.put(bq::single("a"sv), 1).put(bq::single("old"sv), 2);
    auto defaults = bq::doc{}(bq::single("tls"sv), bq::doc{}(bq::self, 10)(bq::single("on"sv), 1));
    auto const expected = defaults.at(bq::single("tls"sv));

    auto& result = root(bq::single("a"sv), defaults.find(bq::single("tls"sv)))(
        bq::single("b"sv), std::as_const(defaults).find(bq::single("tls"sv)));

    BOOST_TEST(&result == &root);
    BOOST_TEST((root.at(bq::single("a"sv)) == expected));
    BOOST_TEST((root.at(bq::single("b"sv)) == expected));
    BOOST_TEST((defaults.at(bq::single("tls"sv)) == expected));
}

BOOST_AUTO_TEST_CASE(a_null_tree_pointer_changes_nothing_and_returns_the_receiver) {
    bq::doc root;
    bq::doc const* const absent = nullptr;

    auto& result = root(bq::single("a"sv), absent)(bq::locator("a#x"), root.find(bq::any("x")));

    BOOST_TEST(&result == &root);
    BOOST_TEST(root.children().empty());
    static_assert(std::is_same_v<decltype(bq::doc{}(bq::single("a"sv), absent)), bq::doc&&>);
}

BOOST_AUTO_TEST_CASE(conditional_sources_win_over_a_codec_and_put_keeps_using_the_codec) {
    note_tree const source(app::note{"source"});
    note_tree root;

    root(bq::single("absent"sv), std::optional<int>())(
        bq::single("present"sv), std::optional<int>(5))(bq::single("pointer"sv), &source);

    BOOST_TEST(keys_of(root.children()) == (std::vector<std::string>{"present", "pointer"}));
    BOOST_TEST(root.at(bq::single("present"sv)).payload().text == "int 5");
    BOOST_TEST((root.at(bq::single("pointer"sv)) == source));

    root.put(bq::single("optional"sv), std::optional<int>());
    root.put(bq::single("encoded"sv), &source);
    BOOST_TEST(root.at(bq::single("optional"sv)).payload().text == "optional");
    BOOST_TEST(root.at(bq::single("encoded"sv)).payload().text == "pointer");
}

BOOST_AUTO_TEST_CASE(other_pointers_keep_codec_dispatch) {
    bq::doc root;
    char const* const text = "barraquito";
    root(bq::single("name"sv), text);
    BOOST_TEST(root.as<std::string>(bq::single("name"sv)) == "barraquito");

    using note_list = bq::tree<app::note>;
    note_list const other(app::note{"other"});
    note_tree notes;
    notes(bq::single("a"sv), &other);
    BOOST_TEST(notes.at(bq::single("a"sv)).payload().text == "pointer");

    static_assert(!composable<bq::doc&, bq::single_segment<std::string_view>, int*>);
    static_assert(!composable<bq::doc&, bq::single_segment<std::string_view>, labelled_tree*>);
}

BOOST_AUTO_TEST_CASE(unsupported_conditional_sources_are_constrained_out) {
    using name = bq::single_segment<std::string_view>;
    static_assert(!composable<bq::doc const&, name, std::optional<int>>);
    static_assert(!composable<bq::doc const&, name, bq::doc const*>);
    static_assert(!composable<bq::doc&, name, std::optional<std::vector<int>>>);
    static_assert(!composable<bq::doc&, name, std::optional<labelled_tree>>);
    static_assert(!composable<bq::doc&, char const*, std::optional<int>>);
    static_assert(!composable<owner_tree&, bq::nth_segment, owner_tree*>);
    static_assert(!composable<fixed_tree&, name, fixed_tree const*>);
    static_assert(composable<fixed_tree&, bq::path<>, fixed_tree const*>);
}

BOOST_AUTO_TEST_CASE(pmr_replacement_through_a_pointer_keeps_the_destination_resources) {
    bq::test::counting_resource source_arena;
    bq::test::counting_resource destination_arena;
    auto const long_key = bq::test::long_text('k');
    pmr_doc source(&source_arena);
    source(bq::self, bq::test::long_text('p'))(bq::single(std::string_view(long_key)),
                                               bq::test::long_text('v'));

    pmr_doc root(&destination_arena);
    root(bq::single("server"sv), &source);

    auto const& replaced = root.at(bq::single("server"sv));
    BOOST_TEST((replaced == source));
    BOOST_TEST(replaced.payload().get_allocator().resource() == &destination_arena);
    auto const& [child_key, child] = replaced.children()[0];
    BOOST_TEST(child_key.get_allocator().resource() == &destination_arena);
    BOOST_TEST(child.payload().get_allocator().resource() == &destination_arena);
    BOOST_TEST(source.as<std::string>(bq::single(std::string_view(long_key))) ==
               bq::test::long_text('v'));
}

BOOST_AUTO_TEST_SUITE_END()
