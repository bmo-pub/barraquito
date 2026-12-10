#include <bq/doc.hpp>
#include <bq/functional.hpp>
#include <bq/path.hpp>
#include <bq/segment/locator.hpp>
#include <bq/traversal.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <memory_resource>
#include <optional>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

// root
// ├─ a
// │  ├─ x
// │  └─ y
// └─ b
bq::doc make_sample() {
    return bq::doc{}(bq::single("a") / bq::append("x"), 1)(bq::single("a") / bq::append("y"),
                                                           2)(bq::append("b"), 3);
}

template <class Node>
std::string name_of(Node const& node) {
    return node.key() ? std::string(*node.key()) : std::string("<root>");
}

// root
// ├─ item
// │  └─ v
// ├─ other
// └─ item
//    ├─ v
//    └─ v
bq::doc make_repeated() {
    bq::doc doc;
    doc(bq::append("item"))(bq::nth("item", 0) / bq::append("v"), 1)(bq::append("other"), 2);
    doc(bq::append("item"))(bq::nth("item", 1) / bq::append("v"), 3);
    doc(bq::nth("item", 1) / bq::append("v"), 4);
    return doc;
}

using bq::test::list_tree;
using bq::test::map_tree;
using pre_fn = decltype([](auto const&) {});

template <class Tree>
concept walkable =
    requires(Tree&& tree, pre_fn f) { bq::traversal::pre(std::forward<Tree>(tree), f); } ||
    requires(Tree&& tree, pre_fn f) { bq::traversal::post(std::forward<Tree>(tree), f); } ||
    requires(Tree&& tree, pre_fn f) { bq::traversal::pre_post(std::forward<Tree>(tree), f, f); };

template <class Tree>
concept walks_lvalues = requires(Tree& tree, pre_fn f) {
    bq::traversal::pre(tree, f);
    bq::traversal::post(tree, f);
    bq::traversal::pre_post(tree, f, f);
};

static_assert(walks_lvalues<bq::doc> && walks_lvalues<bq::doc const>);
static_assert(!walkable<bq::doc> && !walkable<bq::doc const> && !walkable<bq::doc&&>);
static_assert(!walkable<list_tree> && walks_lvalues<list_tree> && walks_lvalues<map_tree>);
static_assert(!walks_lvalues<int>);

template <class F, class Tree>
concept pre_callback = requires(Tree& tree, F f) { bq::traversal::pre(tree, f); };

template <class F, class Tree>
concept post_callback = requires(Tree& tree, F f) { bq::traversal::post(tree, f); };

using prune_fn = decltype([](auto const&) { return bq::traversal::pre_result::prune; });
using int_fn = decltype([](auto const&) { return 1; });
static_assert(pre_callback<prune_fn, bq::doc> && !post_callback<prune_fn, bq::doc>);
static_assert(!pre_callback<int_fn, bq::doc> && !post_callback<int_fn, bq::doc>);

template <class Context>
concept has_key = requires(Context const& c) { c.key(); };

template <class Context>
concept has_path = requires(Context const& c) { c.to_path(); };

template <class Context>
concept has_locator = requires(Context const& c) { c.to_locator(); };

using doc_context = bq::traversal::context<bq::doc>;
using const_doc_context = bq::traversal::context<bq::doc const>;
using list_context = bq::traversal::context<list_tree>;
using map_context = bq::traversal::context<map_tree>;
static_assert(has_key<doc_context> && has_path<doc_context> && has_locator<doc_context>);
static_assert(has_key<const_doc_context> && has_path<const_doc_context> &&
              has_locator<const_doc_context>);
static_assert(!has_key<list_context> && has_path<list_context> && !has_locator<list_context>);
static_assert(has_key<map_context> && has_path<map_context> && !has_locator<map_context>);
static_assert(!std::is_copy_constructible_v<doc_context>);
static_assert(std::is_convertible_v<doc_context const&, bq::doc&>);
static_assert(std::is_convertible_v<const_doc_context const&, bq::doc const&>);
static_assert(!std::is_convertible_v<const_doc_context const&, bq::doc&>);

} // namespace

BOOST_AUTO_TEST_SUITE(traversal)

BOOST_AUTO_TEST_CASE(pre_visits_each_node_before_its_children) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto const* const hit =
        bq::traversal::pre(doc, [&](auto const& node) { visited.push_back(name_of(node)); });
    BOOST_TEST(hit == nullptr);
    BOOST_TEST((visited == std::vector<std::string>{"<root>", "a", "x", "y", "b"}));
}

BOOST_AUTO_TEST_CASE(post_visits_each_node_after_its_children) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto const* const hit =
        bq::traversal::post(doc, [&](auto const& node) { visited.push_back(name_of(node)); });
    BOOST_TEST(hit == nullptr);
    BOOST_TEST((visited == std::vector<std::string>{"x", "y", "a", "b", "<root>"}));
}

BOOST_AUTO_TEST_CASE(pre_post_visits_each_node_before_and_after_its_children) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto const* const hit = bq::traversal::pre_post(
        doc, [&](auto const& node) { visited.push_back("+" + name_of(node)); },
        [&](auto const& node) { visited.push_back("-" + name_of(node)); });
    BOOST_TEST(hit == nullptr);
    BOOST_TEST((visited == std::vector<std::string>{"+<root>", "+a", "+x", "-x", "+y", "-y", "-a",
                                                    "+b", "-b", "-<root>"}));
}

BOOST_AUTO_TEST_CASE(pre_post_accepts_noop_for_either_side) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto record = [&](auto const& node) { visited.push_back(name_of(node)); };
    BOOST_TEST(bq::traversal::pre_post(doc, bq::noop, record) == nullptr);
    BOOST_TEST(bq::traversal::pre_post(doc, record, bq::noop) == nullptr);
    BOOST_TEST((visited == std::vector<std::string>{"x", "y", "a", "b", "<root>", "<root>", "a",
                                                    "x", "y", "b"}));
}

BOOST_AUTO_TEST_CASE(prune_skips_the_descendants_of_a_node) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    bq::traversal::pre_post(
        doc,
        [&](auto const& node) {
            visited.push_back("+" + name_of(node));
            return name_of(node) == "a" ? bq::traversal::pre_result::prune
                                        : bq::traversal::pre_result::next;
        },
        [&](auto const& node) { visited.push_back("-" + name_of(node)); });
    BOOST_TEST((visited == std::vector<std::string>{"+<root>", "+a", "-a", "+b", "-b", "-<root>"}));
}

BOOST_AUTO_TEST_CASE(prune_on_the_root_skips_every_descendant) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    bq::traversal::pre(doc, [&](auto const& node) {
        visited.push_back(name_of(node));
        return bq::traversal::pre_result::prune;
    });
    BOOST_TEST((visited == std::vector<std::string>{"<root>"}));
}

BOOST_AUTO_TEST_CASE(halt_in_pre_stops_the_walk_and_returns_the_node) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto* const hit = bq::traversal::pre_post(
        doc,
        [&](auto const& node) {
            visited.push_back("+" + name_of(node));
            return node.tree().payload() == bq::doc{}.put(1).payload()
                       ? bq::traversal::pre_result::halt
                       : bq::traversal::pre_result::next;
        },
        [&](auto const& node) { visited.push_back("-" + name_of(node)); });
    static_assert(std::is_same_v<decltype(hit), bq::doc* const>);
    BOOST_TEST(hit == &doc.at(bq::single("a") / bq::single("x")));
    BOOST_TEST((visited == std::vector<std::string>{"+<root>", "+a", "+x"}));
}

BOOST_AUTO_TEST_CASE(halt_in_post_stops_the_walk_and_returns_the_node) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    auto* const hit = bq::traversal::post(doc, [&](auto const& node) {
        visited.push_back(name_of(node));
        return name_of(node) == "a" ? bq::traversal::post_result::halt
                                    : bq::traversal::post_result::next;
    });
    BOOST_TEST(hit == &doc.at(bq::single("a")));
    BOOST_TEST((visited == std::vector<std::string>{"x", "y", "a"}));
}

BOOST_AUTO_TEST_CASE(halt_on_the_root_returns_the_root) {
    auto doc = make_sample();
    BOOST_TEST(bq::traversal::pre(
                   doc, [](auto const&) { return bq::traversal::pre_result::halt; }) == &doc);
    BOOST_TEST(bq::traversal::post(doc, [](auto const& node) {
                   return node.parent() ? bq::traversal::post_result::next
                                        : bq::traversal::post_result::halt;
               }) == &doc);
}

BOOST_AUTO_TEST_CASE(the_root_is_visited_at_depth_zero_without_a_key_or_parent) {
    auto doc = make_sample();
    int roots = 0;
    bq::traversal::pre(doc, [&](auto const& node) {
        if (!node.parent()) {
            ++roots;
            BOOST_TEST(&node.tree() == &doc);
            BOOST_TEST(node.key() == nullptr);
            BOOST_TEST(node.depth() == 0u);
            BOOST_TEST(node.index() == 0u);
        }
    });
    BOOST_TEST(roots == 1);
}

BOOST_AUTO_TEST_CASE(parent_links_every_ancestor_up_to_the_root) {
    auto doc = make_sample();
    std::vector<std::string> chain;
    bq::traversal::pre(doc, [&](auto const& node) {
        if (name_of(node) == "y") {
            for (auto const* at = &node; at; at = at->parent()) {
                chain.push_back(name_of(*at) + "@" + std::to_string(at->depth()));
            }
            BOOST_TEST(&node.parent()->tree() == &doc.at(bq::single("a")));
        }
    });
    BOOST_TEST((chain == std::vector<std::string>{"y@2", "a@1", "<root>@0"}));
}

BOOST_AUTO_TEST_CASE(index_is_the_position_among_the_siblings) {
    auto doc = make_sample();
    std::vector<std::string> indices;
    bq::traversal::pre(doc, [&](auto const& node) {
        indices.push_back(name_of(node) + std::to_string(node.index()));
    });
    BOOST_TEST((indices == std::vector<std::string>{"<root>0", "a0", "x0", "y1", "b1"}));
}

BOOST_AUTO_TEST_CASE(a_callback_can_take_the_tree_directly) {
    auto doc = make_sample();
    int sum = 0;
    bq::traversal::pre(doc, [&](bq::doc& tree) {
        if (auto const value = tree.as<int>(std::nullopt)) {
            sum += *value;
        }
    });
    bq::traversal::post(std::as_const(doc), [&](bq::doc const& tree) { sum += tree.as<int>(0); });
    BOOST_TEST(sum == 12);
}

BOOST_AUTO_TEST_CASE(to_path_with_repeated_keys_round_trips_through_at) {
    auto doc = make_repeated();
    int visited = 0;
    bq::traversal::pre(doc, [&](auto const& node) {
        ++visited;
        BOOST_TEST(&doc.at(node.to_path()) == &node.tree());
    });
    BOOST_TEST(visited == 7);
    BOOST_TEST(&doc.at(bq::nth("item", 1) / bq::nth("v", 1)) ==
               bq::traversal::pre(doc, [](bq::doc const& tree) {
                   return tree.as<int>(0) == 4 ? bq::traversal::pre_result::halt
                                               : bq::traversal::pre_result::next;
               }));
}

BOOST_AUTO_TEST_CASE(to_path_is_an_owning_value) {
    auto doc = make_repeated();
    std::vector<decltype(std::declval<bq::traversal::context<bq::doc> const&>().to_path())> paths;
    bq::traversal::pre(doc, [&](auto const& node) { paths.push_back(node.to_path()); });
    BOOST_TEST(doc.at(paths.back()).as<int>() == 4);
    BOOST_TEST(&doc.at(paths.front()) == &doc);
}

BOOST_AUTO_TEST_CASE(to_path_of_the_root_is_an_empty_path) {
    auto doc = make_repeated();
    auto const copy = doc;
    std::vector<decltype(std::declval<bq::traversal::context<bq::doc> const&>().to_path())> paths;
    bq::traversal::pre(doc, [&](auto const& node) {
        if (!node.parent()) {
            paths.push_back(node.to_path());
        }
    });
    auto const& root = paths.front();
    BOOST_TEST(&doc.at(root) == &doc);
    BOOST_TEST(doc.find(root) == &doc);
    BOOST_TEST(&doc[root] == &doc);
    BOOST_TEST(&doc.at(root / bq::nth("item", 1)) == &doc.at(bq::nth("item", 1)));
    BOOST_CHECK_EXCEPTION(std::ignore = doc.at(root / bq::single("missing")), bq::resolution_error,
                          [](bq::resolution_error const& e) { return e.depth() == 0; });
    BOOST_TEST(!doc.erase(root));
    BOOST_TEST((doc == copy));
}

BOOST_AUTO_TEST_CASE(to_locator_writes_key_and_ordinal_per_level) {
    auto doc = make_repeated();
    std::vector<std::string> locators;
    bq::traversal::pre(doc, [&](auto const& node) { locators.push_back(node.to_locator()); });
    BOOST_TEST((locators == std::vector<std::string>{"", "item#0", "item#0/v#0", "other#0",
                                                     "item#1", "item#1/v#0", "item#1/v#1"}));
}

BOOST_AUTO_TEST_CASE(to_locator_escapes_keys_and_round_trips_through_at) {
    bq::doc doc;
    doc(bq::append("~a/b$c#d"))(bq::single("~a/b$c#d") / bq::append("$"), 1)(bq::append(""), 2);
    std::vector<std::string> locators;
    bq::traversal::pre(doc, [&](auto const& node) {
        if (node.parent()) {
            locators.push_back(node.to_locator());
            BOOST_TEST(&doc.at(bq::locator(node.to_locator())) == &node.tree());
        }
    });
    BOOST_TEST(
        (locators == std::vector<std::string>{"~0a~1b~2c~3d#0", "~0a~1b~2c~3d#0/~2#0", "#0"}));
}

BOOST_AUTO_TEST_CASE(shortest_to_locator_writes_a_bare_key_when_the_key_is_unique) {
    auto doc = make_repeated();
    std::vector<std::string> locators;
    bq::traversal::pre(doc, [&](auto const& node) { locators.push_back(node.to_locator(true)); });
    BOOST_TEST((locators == std::vector<std::string>{"", "item#0", "item#0/v", "other", "item#1",
                                                     "item#1/v#0", "item#1/v#1"}));
}

BOOST_AUTO_TEST_CASE(shortest_to_locator_handles_empty_and_escaped_keys) {
    bq::doc doc;
    doc(bq::append("~a/b$c#d"))(bq::single("~a/b$c#d") / bq::append("$"), 1);
    doc(bq::append(""))(bq::nth("", 0) / bq::append(""), 2)(bq::nth("", 0) / bq::append("x"), 3);
    doc(bq::nth("", 0) / bq::append(""), 4)(bq::append(""), 5);
    std::vector<std::string> locators;
    bq::traversal::pre(doc, [&](auto const& node) { locators.push_back(node.to_locator(true)); });
    BOOST_TEST((locators == std::vector<std::string>{"", "~0a~1b~2c~3d", "~0a~1b~2c~3d/~2", "#0",
                                                     "#0/#0", "#0/x", "#0/#1", "#1"}));
}

BOOST_AUTO_TEST_CASE(both_locator_forms_resolve_to_the_node) {
    bq::doc unique;
    unique(bq::append("a"))(bq::single("a") / bq::append("b"), 1)(bq::append("c"), 2);
    bq::doc escaped;
    escaped(bq::append("~/$#"))(bq::single("~/$#") / bq::append("~/$#"), 1)(bq::append("#"), 2);
    escaped(bq::single("~/$#") / bq::append("$"), 3);
    bq::doc empty_unique;
    empty_unique(bq::append(""))(bq::single("") / bq::append(""), 1)(bq::append("k"), 2);
    bq::doc empty_repeated;
    empty_repeated(bq::append(""), 1)(bq::append(""), 2)(bq::nth("", 1) / bq::append(""), 3);
    empty_repeated(bq::nth("", 1) / bq::append(""), 4);
    for (auto* doc : {&unique, &escaped, &empty_unique, &empty_repeated}) {
        auto repeated = make_repeated();
        for (auto* tree : {doc, &repeated}) {
            bq::traversal::pre(*tree, [&](auto const& node) {
                if (node.parent()) {
                    BOOST_TEST(&tree->at(bq::locator(node.to_locator(true))) == &node.tree());
                    BOOST_TEST(&tree->at(bq::locator(node.to_locator(false))) == &node.tree());
                    BOOST_TEST(node.to_locator() == node.to_locator(false));
                }
            });
        }
    }
}

BOOST_AUTO_TEST_CASE(children_added_by_a_pre_callback_are_visited) {
    auto doc = make_sample();
    std::vector<std::string> visited;
    bq::traversal::pre(doc, [&](auto const& node) {
        visited.push_back(name_of(node));
        if (name_of(node) == "b") {
            node.tree()(bq::append("c"), 4)(bq::append("d"), 5);
        }
    });
    BOOST_TEST((visited == std::vector<std::string>{"<root>", "a", "x", "y", "b", "c", "d"}));
}

BOOST_AUTO_TEST_CASE(callbacks_can_change_the_current_node_and_its_descendants) {
    auto doc = make_sample();
    bq::traversal::pre_post(
        doc,
        [](bq::doc& tree) {
            if (tree.children().size() == 2 && tree.find(bq::single("x"))) {
                tree.erase(bq::single("x"));
            }
        },
        [](bq::doc& tree) { tree.put(tree.as<int>(0) * 10); });
    BOOST_TEST(doc.at(bq::single("a") / bq::single("y")).as<int>() == 20);
    BOOST_TEST(doc.at(bq::single("b")).as<int>() == 30);
    BOOST_TEST(doc.find(bq::single("a") / bq::single("x")) == nullptr);
}

BOOST_AUTO_TEST_CASE(an_exception_from_a_callback_passes_through_and_changes_stay) {
    auto doc = make_sample();
    struct stop {};
    BOOST_CHECK_THROW(bq::traversal::post(doc,
                                          [](auto const& node) {
                                              if (name_of(node) == "a") {
                                                  throw stop{};
                                              }
                                              node.tree().put(0);
                                          }),
                      stop);
    BOOST_TEST(doc.at(bq::single("a") / bq::single("x")).as<int>() == 0);
    BOOST_TEST(doc.at(bq::single("a") / bq::single("y")).as<int>() == 0);
    BOOST_TEST(doc.at(bq::single("b")).as<int>() == 3);
}

BOOST_AUTO_TEST_CASE(a_const_tree_gives_const_nodes_and_a_const_result) {
    auto const doc = make_sample();
    auto const* const hit = bq::traversal::pre(doc, [](auto const& node) {
        static_assert(std::is_same_v<decltype(node.tree()), bq::doc const&>);
        return name_of(node) == "y" ? bq::traversal::pre_result::halt
                                    : bq::traversal::pre_result::next;
    });
    static_assert(std::is_same_v<decltype(hit), bq::doc const* const>);
    BOOST_TEST(hit == &doc.at(bq::single("a") / bq::single("y")));
    BOOST_TEST(bq::traversal::post(doc, [&](auto const& node) {
                   BOOST_TEST(&doc.at(node.to_path()) == &node.tree());
                   if (node.parent()) {
                       BOOST_TEST(&doc.at(bq::locator(node.to_locator())) == &node.tree());
                   }
               }) == nullptr);
}

BOOST_AUTO_TEST_CASE(a_pmr_document_is_walked_with_paths_and_locators) {
    std::pmr::monotonic_buffer_resource resource;
    bq::pmr::doc doc(&resource);
    doc(bq::append("item"), 1)(bq::append("item"), 2);
    std::vector<std::string> locators;
    bq::traversal::pre(doc, [&](auto const& node) {
        static_assert(std::is_same_v<decltype(node.tree()), bq::pmr::doc&>);
        BOOST_TEST(&doc.at(node.to_path()) == &node.tree());
        locators.push_back(node.to_locator());
    });
    BOOST_TEST((locators == std::vector<std::string>{"", "item#0", "item#1"}));
}

BOOST_AUTO_TEST_CASE(vector_children_are_walked_with_index_paths) {
    auto tree = bq::test::make_list_sample();
    std::vector<int> payloads;
    bq::traversal::pre(tree, [&](auto const& node) {
        payloads.push_back(node.tree().payload());
        BOOST_TEST(&tree.at(node.to_path()) == &node.tree());
    });
    BOOST_TEST((payloads == std::vector<int>{0, 1, 2, 21, 22, 3}));
}

BOOST_AUTO_TEST_CASE(map_children_are_walked_with_key_paths) {
    auto tree = bq::test::make_map_sample();
    std::vector<std::string> visited;
    bq::traversal::pre(tree, [&](auto const& node) {
        visited.push_back(name_of(node) + std::to_string(node.index()));
        BOOST_TEST(&tree.at(node.to_path()) == &node.tree());
    });
    BOOST_TEST((visited == std::vector<std::string>{"<root>0", "log0", "net1", "timeout0"}));
}

BOOST_AUTO_TEST_SUITE_END()
