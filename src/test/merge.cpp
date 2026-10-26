#include <bq/doc.hpp>
#include <bq/merge_error.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <functional>
#include <map>
#include <memory_resource>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using bq::test::fails_with;
using namespace std::string_view_literals;

template <class T>
using string_ordered_map = bq::ordered_map<std::string, T>;

template <class T>
using string_map = std::map<std::string, T>;

template <class T>
using string_hash_map = std::unordered_map<std::string, T>;

using multimap_tree = bq::assoc_tree<std::string, std::string>;
using ordered_map_tree = bq::tree<std::string, string_ordered_map>;
using map_tree = bq::tree<std::string, string_map>;
using hash_map_tree = bq::tree<std::string, string_hash_map>;

using keyed_trees = std::tuple<multimap_tree, ordered_map_tree, map_tree, hash_map_tree>;
using sequence_ordered_trees = std::tuple<multimap_tree, ordered_map_tree>;

template <class Tree>
Tree& add(Tree& parent, std::string key, Tree child) {
    auto& children = parent.children();
    if constexpr (requires { children.emplace_back(std::move(key), std::move(child)).second; }) {
        auto&& added = children.emplace_back(std::move(key), std::move(child));
        if constexpr (requires { added.first->second; }) {
            return added.first->second;
        } else {
            return added.second;
        }
    } else {
        return children.emplace(std::move(key), std::move(child)).first->second;
    }
}

template <class Tree>
Tree node(std::string payload, std::vector<std::pair<std::string, Tree>> children = {}) {
    Tree tree(std::move(payload));
    for (auto& [key, child] : children) {
        add(tree, std::move(key), std::move(child));
    }
    return tree;
}

template <class Tree>
std::string describe(Tree const& tree) {
    std::string text = tree.payload();
    if (tree.children().empty()) {
        return text;
    }
    std::vector<std::string> entries;
    for (auto const& [key, child] : tree.children()) {
        entries.push_back(key + ": " + describe(child));
    }
    if constexpr (
        requires { typename Tree::children_type::hasher; } &&
        !requires { tree.children().front(); }) {
        std::ranges::sort(entries);
    }
    text += "[";
    for (std::size_t i = 0; i < entries.size(); ++i) {
        text += (i == 0 ? "" : ", ") + entries[i];
    }
    return text + "]";
}

template <class Tree>
Tree recursive_destination() {
    return node<Tree>("D",
                      {{"a", node<Tree>("A", {{"x", node<Tree>("X")}})}, {"b", node<Tree>("B")}});
}

template <class Tree>
Tree recursive_source() {
    return node<Tree>("S",
                      {{"a", node<Tree>("Q", {{"y", node<Tree>("Y")}})}, {"c", node<Tree>("C")}});
}

multimap_tree with_duplicates(std::string payload, std::string key) {
    multimap_tree tree(std::move(payload));
    tree.children().emplace_back(key, multimap_tree("A"));
    tree.children().emplace_back(key, multimap_tree("B"));
    return tree;
}

bool equivalent_ignoring_case(std::string_view lhs, std::string_view rhs) {
    return std::ranges::equal(lhs, rhs, [](unsigned char l, unsigned char r) {
        return std::tolower(l) == std::tolower(r);
    });
}

struct folding_hash {
    int id = 0;

    std::size_t operator()(std::string const& key) const {
        std::string folded;
        for (unsigned char c : key) {
            folded.push_back(static_cast<char>(std::tolower(c)));
        }
        return std::hash<std::string>{}(folded);
    }
};

struct folding_equal {
    int id = 0;

    bool operator()(std::string const& lhs, std::string const& rhs) const {
        return equivalent_ignoring_case(lhs, rhs);
    }
};

using folding_tree = bq::assoc_tree<std::string, std::string, folding_hash, folding_equal>;

folding_tree folding_node(std::string payload, int id) {
    return folding_tree(std::move(payload),
                        folding_tree::children_type(folding_hash{id}, folding_equal{id}));
}

struct folding_less {
    int id = 0;

    bool operator()(std::string const& lhs, std::string const& rhs) const {
        return std::ranges::lexicographical_compare(lhs, rhs, [](unsigned char l, unsigned char r) {
            return std::tolower(l) < std::tolower(r);
        });
    }
};

template <class T>
using folding_map = std::map<std::string, T, folding_less>;

using folding_map_tree = bq::tree<std::string, folding_map>;

struct throwing_assignment {
    int value;
    static inline int failing_value = 0;

    explicit throwing_assignment(int value) : value(value) {}

    throwing_assignment(throwing_assignment const&) = default;

    throwing_assignment& operator=(throwing_assignment const& other) {
        if (other.value == failing_value) {
            throw std::runtime_error("throwing_assignment");
        }
        value = other.value;
        return *this;
    }

    friend bool operator==(throwing_assignment const&, throwing_assignment const&) = default;
};

using throwing_tree = bq::assoc_tree<std::string, throwing_assignment>;
using no_default_tree = bq::assoc_tree<std::string, bq::test::no_default>;
using pmr_doc = bq::pmr::basic_doc<16>;

template <class Tree, class Source>
concept mergeable = requires(Tree&& tree, Source&& source) {
    std::forward<Tree>(tree).merge(std::forward<Source>(source));
};

} // namespace

BOOST_AUTO_TEST_SUITE(merge)

BOOST_AUTO_TEST_CASE_TEMPLATE(merge_replaces_the_root_payload_and_merges_children_recursively, Tree,
                              keyed_trees) {
    auto destination = recursive_destination<Tree>();
    destination.merge(recursive_source<Tree>());
    BOOST_TEST(describe(destination) == "S[a: Q[x: X, y: Y], b: B, c: C]");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(sequence_ordered_children_append_new_entries_after_existing_ones,
                              Tree, sequence_ordered_trees) {
    auto destination = node<Tree>("D", {{"m", node<Tree>("M")}, {"b", node<Tree>("B")}});
    auto const source =
        node<Tree>("S", {{"z", node<Tree>("Z")}, {"b", node<Tree>("Q")}, {"a", node<Tree>("A")}});
    destination.merge(source);
    BOOST_TEST(describe(destination) == "S[m: M, b: Q, z: Z, a: A]");
}

BOOST_AUTO_TEST_CASE(map_children_keep_comparator_order) {
    auto destination = node<map_tree>("D", {{"m", node<map_tree>("M")}});
    destination.merge(
        node<map_tree>("S", {{"z", node<map_tree>("Z")}, {"a", node<map_tree>("A")}}));
    BOOST_TEST(bq::test::keys_of(destination.children()) ==
               (std::vector<std::string>{"a", "m", "z"}));
}

BOOST_AUTO_TEST_CASE(unordered_children_receive_every_entry) {
    auto destination = node<hash_map_tree>("D", {{"m", node<hash_map_tree>("M")}});
    destination.merge(node<hash_map_tree>(
        "S", {{"z", node<hash_map_tree>("Z")}, {"m", node<hash_map_tree>("N")}}));
    BOOST_TEST(destination.children().size() == 2u);
    BOOST_TEST(destination.children().at("m").payload() == "N");
    BOOST_TEST(destination.children().at("z").payload() == "Z");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merge_returns_the_receiving_tree, Tree, keyed_trees) {
    auto destination = recursive_destination<Tree>();
    auto const source = recursive_source<Tree>();
    Tree& copied = destination.merge(source);
    Tree& moved = destination.merge(recursive_source<Tree>());
    BOOST_TEST(&copied == &destination);
    BOOST_TEST(&moved == &destination);
}

BOOST_AUTO_TEST_CASE(empty_payloads_replace_payloads_of_trees_with_children) {
    auto destination = node<multimap_tree>(
        "D", {{"a", node<multimap_tree>("A", {{"x", node<multimap_tree>("X")}})}});
    destination.merge(node<multimap_tree>("", {{"a", node<multimap_tree>("")}}));
    BOOST_TEST(describe(destination) == "[a: [x: X]]");
}

BOOST_AUTO_TEST_CASE(empty_source_children_keep_destination_children) {
    auto destination = recursive_destination<multimap_tree>();
    destination.merge(multimap_tree("S"));
    BOOST_TEST(describe(destination) == "S[a: A[x: X], b: B]");
}

BOOST_AUTO_TEST_CASE(merge_at_a_path_merges_into_an_existing_descendant) {
    auto destination = recursive_destination<multimap_tree>();
    destination.at(bq::single("a"))
        .merge(node<multimap_tree>("Q", {{"y", node<multimap_tree>("Y")}}));
    BOOST_TEST(describe(destination) == "D[a: Q[x: X, y: Y], b: B]");
}

BOOST_AUTO_TEST_CASE(merge_through_subscript_creates_the_target_first) {
    auto destination = recursive_destination<multimap_tree>();
    destination[bq::single("n") / bq::single("m")].merge(recursive_source<multimap_tree>());
    BOOST_TEST(describe(destination) == "D[a: A[x: X], b: B, n: [m: S[a: Q[y: Y], c: C]]]");
}

BOOST_AUTO_TEST_CASE(copy_source_is_not_modified) {
    auto destination = recursive_destination<multimap_tree>();
    auto const source = recursive_source<multimap_tree>();
    auto mutable_source = recursive_source<multimap_tree>();
    destination.merge(source);
    destination.merge(mutable_source);
    BOOST_TEST((source == recursive_source<multimap_tree>()));
    BOOST_TEST((mutable_source == recursive_source<multimap_tree>()));
}

BOOST_AUTO_TEST_CASE(move_source_transfers_payloads_and_branches) {
    auto const payload = bq::test::long_text('p');
    auto const branch = bq::test::long_text('b');
    auto destination = node<multimap_tree>("D", {{"a", node<multimap_tree>("A")}});
    auto source = node<multimap_tree>(
        payload, {{"a", node<multimap_tree>(payload)}, {"n", node<multimap_tree>(branch)}});
    destination.merge(std::move(source));
    BOOST_TEST(describe(destination) == payload + "[a: " + payload + ", n: " + branch + "]");
}

BOOST_AUTO_TEST_CASE(repeated_source_keys_fail_even_without_a_destination_match) {
    multimap_tree destination("D");
    BOOST_TEST(fails_with([&] { destination.merge(with_duplicates("S", "item")); }, 0,
                          bq::merge_errc::repeated_source_key));
    BOOST_TEST(destination.children().count("item") <= 1u);
}

BOOST_AUTO_TEST_CASE(missing_branches_are_inserted_whole_with_their_duplicates) {
    multimap_tree destination("D");
    multimap_tree source("S");
    source.children().emplace_back("group", with_duplicates("G", "item"));
    destination.merge(source);
    BOOST_TEST(describe(destination) == "S[group: G[item: A, item: B]]");
}

BOOST_AUTO_TEST_CASE(repeated_source_keys_fail_in_a_traversed_branch) {
    multimap_tree destination("D");
    destination.children().emplace_back("group", multimap_tree("H"));
    multimap_tree source("S");
    source.children().emplace_back("group", with_duplicates("G", "item"));
    BOOST_TEST(
        fails_with([&] { destination.merge(source); }, 1, bq::merge_errc::repeated_source_key));
}

BOOST_AUTO_TEST_CASE(unrelated_destination_duplicates_are_retained) {
    auto destination = with_duplicates("D", "item");
    destination.merge(node<multimap_tree>("S", {{"other", node<multimap_tree>("C")}}));
    BOOST_TEST(describe(destination) == "S[item: A, item: B, other: C]");
}

BOOST_AUTO_TEST_CASE(multiple_destination_matches_fail) {
    auto destination = with_duplicates("D", "item");
    BOOST_TEST(fails_with(
        [&] { destination.merge(node<multimap_tree>("S", {{"item", node<multimap_tree>("C")}})); },
        0, bq::merge_errc::ambiguous_destination));
}

BOOST_AUTO_TEST_CASE(nested_destination_ambiguity_reports_its_depth) {
    multimap_tree destination("D");
    destination.children()
        .emplace_back("a", multimap_tree("A"))
        .second.children()
        .emplace_back("b", with_duplicates("B", "item"));
    auto const source = node<multimap_tree>(
        "S",
        {{"a", node<multimap_tree>(
                   "A", {{"b", node<multimap_tree>("B", {{"item", node<multimap_tree>("C")}})}})}});
    BOOST_TEST(
        fails_with([&] { destination.merge(source); }, 2, bq::merge_errc::ambiguous_destination));
}

BOOST_AUTO_TEST_CASE(effects_before_a_failure_remain) {
    multimap_tree destination("D");
    destination.children().emplace_back("item", multimap_tree("A"));
    destination.children().emplace_back("item", multimap_tree("B"));
    auto const source = node<multimap_tree>(
        "S", {{"new", node<multimap_tree>("N")}, {"item", node<multimap_tree>("C")}});
    BOOST_CHECK_THROW(destination.merge(source), bq::merge_error);
    BOOST_TEST(destination.payload() == "S");
    BOOST_TEST(destination.children().count("new") == 1u);
}

BOOST_AUTO_TEST_CASE(merge_error_describes_the_failure) {
    bq::merge_error const error(3, bq::merge_errc::ambiguous_destination);
    BOOST_TEST(error.depth() == 3u);
    BOOST_TEST((error.reason() == bq::merge_errc::ambiguous_destination));
    BOOST_TEST(std::string_view(error.what()) ==
               "bq::merge_error: ambiguous_destination at depth 3");
}

BOOST_AUTO_TEST_CASE(payload_assignment_failures_propagate_after_earlier_effects) {
    using value = throwing_assignment;
    throwing_tree destination(value(1));
    destination.children().emplace_back("a", throwing_tree(value(2)));
    throwing_tree source(value(3));
    source.children().emplace_back("n", throwing_tree(value(4)));
    source.children().emplace_back("a", throwing_tree(value(5)));

    value::failing_value = 5;
    BOOST_CHECK_THROW(destination.merge(source), std::runtime_error);
    value::failing_value = 0;
    BOOST_TEST((destination.payload() == value(3)));
    BOOST_TEST(destination.children().count("n") == 1u);
    BOOST_TEST((destination.children().find("a")->second.payload() == value(2)));
}

BOOST_AUTO_TEST_CASE(matching_follows_stateful_key_equivalence) {
    auto destination = folding_node("D", 1);
    destination.children().emplace_back("Key", folding_node("A", 1));
    auto source = folding_node("S", 2);
    source.children().emplace_back("KEY", folding_node("B", 2));
    source.children().emplace_back("other", folding_node("C", 2));

    destination.merge(source);
    BOOST_TEST(destination.children().size() == 2u);
    BOOST_TEST(destination.children()[0].first == "Key");
    BOOST_TEST(destination.children()[0].second.payload() == "B");
    BOOST_TEST(destination.children().key_eq().id == 1);

    source.children().emplace_back("key", folding_node("D", 2));
    BOOST_TEST(
        fails_with([&] { destination.merge(source); }, 0, bq::merge_errc::repeated_source_key));
}

BOOST_AUTO_TEST_CASE(map_matching_follows_comparator_equivalence) {
    folding_map_tree destination("D", folding_map_tree::children_type(folding_less{1}));
    destination.children().emplace("Key", folding_map_tree("A"));
    folding_map_tree source("S", folding_map_tree::children_type(folding_less{2}));
    source.children().emplace("KEY", folding_map_tree("B"));
    destination.merge(source);
    BOOST_TEST(bq::test::keys_of(destination.children()) == (std::vector<std::string>{"Key"}));
    BOOST_TEST(destination.children().at("key").payload() == "B");
}

BOOST_AUTO_TEST_CASE(documents_merge_by_text_key) {
    bq::doc destination;
    destination.put(bq::single("server"sv) / bq::single("port"sv), 80);
    destination.put(bq::single("name"sv), "old");
    bq::doc source;
    source.put(bq::single("server"sv) / bq::single("host"sv), "localhost");
    source.put(bq::single("name"sv), "new");

    destination.merge(source);
    BOOST_TEST(destination.as<int>(bq::single("server"sv) / bq::single("port"sv)) == 80);
    BOOST_TEST(destination.as<std::string>(bq::single("server"sv) / bq::single("host"sv)) ==
               "localhost");
    BOOST_TEST(destination.as<std::string>(bq::single("name"sv)) == "new");
}

BOOST_AUTO_TEST_CASE(pmr_documents_keep_the_destination_resource) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    auto const long_key = bq::test::long_text('k');
    auto const long_value = bq::test::long_text('v');
    pmr_doc destination(&arena);
    destination.put(bq::single("existing"sv), long_value);
    pmr_doc source(&other);
    source.put(bq::single("existing"sv), long_value + "!");
    source.put(bq::single(std::string_view(long_key)) / bq::single(std::string_view(long_key)),
               long_value);

    destination.merge(source);
    auto const& existing = destination.at(bq::single("existing"sv));
    auto const& [key, added] = destination.children()[1];
    auto const& [nested_key, nested] = added.children()[0];
    BOOST_TEST(existing.as<std::string>() == long_value + "!");
    BOOST_TEST(existing.payload().get_allocator().resource() == &arena);
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(added.get_allocator().resource() == &arena);
    BOOST_TEST(nested_key.get_allocator().resource() == &arena);
    BOOST_TEST(nested.payload().get_allocator().resource() == &arena);
    BOOST_TEST(nested.as<std::string>() == long_value);

    destination.merge(std::move(source));
    BOOST_TEST(destination.at(bq::single(std::string_view(long_key))).get_allocator().resource() ==
               &arena);
}

BOOST_AUTO_TEST_CASE(merge_is_constrained_to_keyed_children_of_the_same_tree) {
    static_assert(mergeable<multimap_tree&, multimap_tree const&>);
    static_assert(mergeable<multimap_tree&, multimap_tree>);
    static_assert(mergeable<map_tree&, map_tree&>);
    static_assert(mergeable<bq::doc&, bq::doc>);
    static_assert(mergeable<no_default_tree&, no_default_tree const&>);
    static_assert(!mergeable<multimap_tree const&, multimap_tree const&>);
    static_assert(!mergeable<multimap_tree&, ordered_map_tree const&>);
    static_assert(!mergeable<multimap_tree&, std::string>);
    static_assert(!mergeable<bq::test::list_tree&, bq::test::list_tree const&>);
}

BOOST_AUTO_TEST_CASE(payloads_without_default_construction_merge) {
    no_default_tree destination(bq::test::no_default(1));
    no_default_tree source(bq::test::no_default(2));
    source.children().emplace_back("a", no_default_tree(bq::test::no_default(3)));
    destination.merge(source);
    BOOST_TEST(destination.children().size() == 1u);
}

BOOST_AUTO_TEST_SUITE_END()
