#include <bq/compact_vector.hpp>
#include <bq/doc.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

using bq::test::compact_list_tree;
using bq::test::config_tree;
using bq::test::copies_during;
using bq::test::counted_key;
using bq::test::fails_with;
using bq::test::list_tree;
using bq::test::list_trees;
using bq::test::make_counted_sample;
using bq::test::make_list_sample;
using bq::test::make_map_sample;
using bq::test::map_tree;
using bq::test::no_default;

template <class T>
using string_ordered_map = bq::ordered_map<std::string, T>;

template <class T>
using string_hash_map = std::unordered_map<std::string, T>;

using ordered_map_tree = bq::tree<int, string_ordered_map>;
using hash_map_tree = bq::tree<int, string_hash_map>;
using map_like_trees = std::tuple<config_tree, ordered_map_tree, map_tree, hash_map_tree>;
using sequence_map_like_trees = std::tuple<config_tree, ordered_map_tree>;
using unique_key_trees = std::tuple<ordered_map_tree, map_tree, hash_map_tree>;

template <class Tree>
Tree& add_entry(Tree& parent, std::string key, typename Tree::payload_type payload) {
    auto& children = parent.children();
    if constexpr (requires { children.emplace_back(std::move(key), Tree(payload)).second; }) {
        auto&& added = children.emplace_back(std::move(key), Tree(payload));
        if constexpr (requires { added.first->second; }) {
            return added.first->second;
        } else {
            return added.second;
        }
    } else {
        return children.emplace(std::move(key), Tree(payload)).first->second;
    }
}

template <class Tree>
Tree make_map_like_sample() {
    Tree root(0);
    add_entry(add_entry(root, "net", 1), "timeout", 30);
    add_entry(root, "log", 2);
    return root;
}

config_tree make_config_sample() {
    auto root = make_map_like_sample<config_tree>();
    add_entry(root, "item", 10);
    add_entry(root, "item", 11);
    return root;
}

struct label {
    std::string_view text;

    friend bool operator<(label lhs, std::string const& rhs) { return lhs.text < rhs; }
    friend bool operator<(std::string const& lhs, label rhs) { return lhs < rhs.text; }
};

template <class T>
using transparent_string_map = std::map<std::string, T, std::less<>>;

using transparent_map_tree = bq::tree<int, transparent_string_map>;

struct pointer_only_less {
    using is_transparent = void;

    bool operator()(std::string const& lhs, std::string const& rhs) const { return lhs < rhs; }
    bool operator()(std::string const& lhs, char const* rhs) const { return lhs < rhs; }
    bool operator()(char const* lhs, std::string const& rhs) const { return lhs < rhs; }
};

template <class T>
using pointer_only_map = std::map<std::string, T, pointer_only_less>;

using pointer_only_tree = bq::tree<int, pointer_only_map>;

class budget_resource : public std::pmr::memory_resource {
public:
    explicit budget_resource(std::size_t allocations) noexcept : allocations_(allocations) {}

private:
    void* do_allocate(std::size_t bytes, std::size_t alignment) override {
        if (allocations_ == 0) {
            throw std::bad_alloc();
        }
        --allocations_;
        return std::pmr::new_delete_resource()->allocate(bytes, alignment);
    }

    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        std::pmr::new_delete_resource()->deallocate(p, bytes, alignment);
    }

    bool do_is_equal(memory_resource const& other) const noexcept override {
        return this == &other;
    }

    std::size_t allocations_;
};

struct fragile {
    static inline int constructions_left = -1;

    int value = 0;

    fragile() {
        if (constructions_left-- == 0) {
            throw std::runtime_error("fragile");
        }
    }

    explicit fragile(int v) : value(v) {}

    friend bool operator==(fragile const&, fragile const&) = default;
};

struct throwing_move_assignment {
    int value = 0;

    throwing_move_assignment() = default;
    explicit throwing_move_assignment(int v) : value(v) {}
    throwing_move_assignment(throwing_move_assignment&&) noexcept = default;
    throwing_move_assignment& operator=(throwing_move_assignment&&) {
        throw std::runtime_error("move assignment");
    }
};

using fragile_trees =
    std::tuple<bq::assoc_tree<std::string, fragile>, bq::tree<fragile, string_ordered_map>,
               bq::tree<fragile, bq::test::string_map>, bq::tree<fragile, string_hash_map>>;
using fragile_lists = std::tuple<bq::tree<fragile>, bq::tree<fragile, bq::compact_vector>>;

template <class Tree, class Path>
concept subscriptable = requires(Tree&& tree, Path const& p) { std::forward<Tree>(tree)[p]; };

template <class Tree, class Path>
concept resolvable = requires(Tree& tree, Path const& p) { tree.at(p); } ||
                     requires(Tree& tree, Path const& p) { tree.find(p); };

template <class Tree, class Path>
concept modifiable = requires(Tree& tree, Path const& p) { tree[p]; };

template <class Tree, class Path>
concept erasable = requires(Tree&& tree, Path const& p) {
    { std::forward<Tree>(tree).erase(p) } -> std::same_as<bool>;
};

static_assert(subscriptable<list_tree&, bq::nth_segment>);
static_assert(!subscriptable<list_tree const&, bq::nth_segment>);
static_assert(!subscriptable<map_tree const&, bq::any_segment<char const*>>);
static_assert(!subscriptable<list_tree&, int>);
static_assert(!subscriptable<bq::tree<no_default>&, bq::nth_segment>);
static_assert(!std::is_default_constructible_v<bq::tree<no_default>>);
static_assert(
    !subscriptable<bq::assoc_tree<std::string, no_default>&, bq::any_segment<std::string_view>>);
static_assert(
    !subscriptable<bq::tree<no_default, string_ordered_map>&, bq::any_segment<std::string_view>>);
static_assert(
    !subscriptable<bq::tree<no_default, bq::test::string_map>&, bq::any_segment<std::string_view>>);
static_assert(
    !subscriptable<bq::tree<no_default, string_hash_map>&, bq::any_segment<std::string_view>>);

static_assert(std::is_same_v<decltype(bq::append("a")), bq::append_segment<std::string_view>>);
static_assert(
    std::is_same_v<decltype(bq::prepend(std::string("a"))), bq::prepend_segment<std::string>>);
static_assert(std::is_same_v<decltype(bq::any("a") / bq::append() / bq::prepend()),
                             bq::path<bq::any_segment<std::string_view>, bq::append_segment<>,
                                      bq::prepend_segment<>>>);

static_assert(modifiable<config_tree, bq::append_segment<char const*>>);
static_assert(modifiable<config_tree, bq::prepend_segment<char const*>>);
static_assert(modifiable<config_tree, bq::append_segment<>>);
static_assert(modifiable<config_tree, bq::prepend_segment<>>);
static_assert(modifiable<ordered_map_tree, bq::prepend_segment<>>);
static_assert(modifiable<map_tree, bq::append_segment<char const*>>);
static_assert(modifiable<hash_map_tree, bq::append_segment<char const*>>);
static_assert(!modifiable<map_tree, bq::prepend_segment<char const*>>);
static_assert(!modifiable<hash_map_tree, bq::prepend_segment<char const*>>);
static_assert(!modifiable<map_tree, bq::append_segment<>>);
static_assert(!modifiable<map_tree, bq::prepend_segment<>>);
static_assert(!modifiable<hash_map_tree, bq::append_segment<>>);
static_assert(!modifiable<hash_map_tree, bq::prepend_segment<>>);
static_assert(modifiable<list_tree, bq::append_segment<>>);
static_assert(modifiable<list_tree, bq::prepend_segment<>>);
static_assert(!modifiable<list_tree, bq::append_segment<char const*>>);
static_assert(!modifiable<list_tree, bq::path<bq::append_segment<>, bq::prepend_segment<int>>>);
static_assert(subscriptable<compact_list_tree&, bq::nth_segment>);
static_assert(modifiable<compact_list_tree, bq::append_segment<>>);
static_assert(modifiable<compact_list_tree, bq::prepend_segment<>>);
static_assert(erasable<compact_list_tree&, bq::nth_segment>);

static_assert(erasable<list_tree&, bq::nth_segment>);
static_assert(erasable<config_tree&, bq::path<bq::any_segment<char const*>, bq::nth_segment>>);
static_assert(erasable<map_tree&, bq::single_segment<char const*>>);
static_assert(!erasable<list_tree const&, bq::nth_segment>);
static_assert(!erasable<config_tree const&, bq::any_segment<char const*>>);
static_assert(!erasable<config_tree&, bq::append_segment<char const*>>);
static_assert(!erasable<config_tree&, bq::path<bq::prepend_segment<>, bq::nth_segment>>);
static_assert(!erasable<list_tree&, bq::append_segment<>>);
static_assert(!erasable<map_tree&, bq::nth_segment>);
static_assert(!erasable<list_tree&, std::tuple<bq::nth_segment>>);
static_assert(!subscriptable<list_tree&, std::tuple<bq::nth_segment>>);
static_assert(
    !modifiable<config_tree, std::tuple<bq::any_segment<char const*>, bq::append_segment<>>>);

static_assert(resolvable<transparent_map_tree, bq::any_segment<label>>);
static_assert(resolvable<transparent_map_tree, bq::single_segment<label>>);
static_assert(!modifiable<transparent_map_tree, bq::any_segment<label>>);
static_assert(!modifiable<transparent_map_tree, bq::single_segment<label>>);
static_assert(!modifiable<transparent_map_tree,
                          bq::path<bq::any_segment<char const*>, bq::single_segment<label>>>);
static_assert(modifiable<transparent_map_tree, bq::any_segment<char const*>>);

static_assert(
    modifiable<
        config_tree,
        bq::path<bq::single_segment<std::string_view>, bq::any_segment<std::string_view>,
                 bq::append_segment<std::string_view>, bq::prepend_segment<std::string_view>>>);
static_assert(modifiable<map_tree, bq::path<bq::single_segment<std::string_view>,
                                            bq::append_segment<std::string_view>>>);
static_assert(modifiable<hash_map_tree, bq::any_segment<std::string_view>>);
static_assert(erasable<map_tree&, bq::single_segment<std::string_view>>);
static_assert(resolvable<pointer_only_tree, bq::single_segment<char const*>>);
static_assert(
    modifiable<pointer_only_tree,
               bq::path<bq::single_segment<std::string>, bq::append_segment<std::string>>>);
static_assert(erasable<pointer_only_tree&, bq::single_segment<std::string>>);

static_assert(!resolvable<config_tree, bq::append_segment<char const*>>);
static_assert(!resolvable<config_tree, bq::prepend_segment<char const*>>);
static_assert(!resolvable<list_tree, bq::append_segment<>>);
static_assert(!resolvable<list_tree, bq::path<bq::nth_segment, bq::prepend_segment<>>>);

} // namespace

BOOST_AUTO_TEST_SUITE(modification)

BOOST_AUTO_TEST_CASE_TEMPLATE(subscript_reaches_an_existing_descendant, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(&root[bq::nth(1) / bq::nth(-1)] == &root.children()[1].children()[1]);
    auto map_root = make_map_sample();
    BOOST_TEST(&map_root[bq::any("net") / bq::single("timeout")] ==
               &map_root.children()["net"].children()["timeout"]);
    BOOST_TEST(map_root.children().size() == 2u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(subscript_follows_the_value_category_of_the_tree, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    static_assert(std::is_same_v<decltype(root[bq::nth(0)]), Tree&>);
    static_assert(std::is_same_v<decltype(std::move(root)[bq::nth(0)]), Tree&&>);
    auto const moved = make_list_sample<Tree>()[bq::nth(1)];
    BOOST_TEST(moved.payload() == 2);
    BOOST_TEST(moved.children().size() == 2u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(subscript_with_empty_path_selects_the_tree_and_creates_nothing, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(&root[bq::self] == &root);
    BOOST_TEST(&root[bq::nth(1) / bq::self] == &root.children()[1]);
    BOOST_TEST((root == make_list_sample<Tree>()));
    static_assert(std::is_same_v<decltype(std::move(root)[bq::self]), Tree&&>);
    static_assert(!subscriptable<Tree const&, bq::path<>>);

    bq::tree<no_default> fixed(no_default(1));
    BOOST_TEST(&fixed[bq::self] == &fixed);
    BOOST_TEST(&fixed[bq::self / bq::self] == &fixed);
    static_assert(!subscriptable<bq::tree<no_default>&, bq::path<bq::nth_segment>>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(subscript_never_creates_for_nth, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(fails_with([&] { root[bq::nth(3)]; }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { root[bq::nth(1) / bq::nth(-3)]; }, 1, bq::resolution_errc::out_of_range));
    BOOST_TEST((root == make_list_sample<Tree>()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nth_selects_in_children_with_0_1_and_several_entries, Tree,
                              list_trees) {
    Tree root(0, {Tree(1, {Tree(11)}), Tree(2)});
    auto const original = root;
    BOOST_TEST(&root[bq::nth(0) / bq::nth(0)] == &root.children()[0].children()[0]);
    BOOST_TEST(&root[bq::nth(0) / bq::nth(-1)] == &root.children()[0].children()[0]);
    BOOST_TEST(
        fails_with([&] { root[bq::nth(0) / bq::nth(1)]; }, 1, bq::resolution_errc::out_of_range));
    BOOST_TEST(
        fails_with([&] { root[bq::nth(1) / bq::nth(0)]; }, 1, bq::resolution_errc::out_of_range));
    BOOST_TEST(&root[bq::nth(-2)] == &root.children()[0]);
    auto config = make_config_sample();
    BOOST_TEST(config[bq::nth(-1)].payload() == 11);
    BOOST_TEST(config[bq::nth(0) / bq::nth(0)].payload() == 30);
    BOOST_TEST(fails_with([&] { config[bq::nth(-5)]; }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST((root == original));
    BOOST_TEST((config == make_config_sample()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(any_and_single_create_a_missing_entry, Tree, map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    auto& dns = root[bq::any("dns")];
    BOOST_TEST(dns.payload() == 0);
    BOOST_TEST(dns.children().empty());
    BOOST_TEST(root.find(bq::single("dns")) == &dns);
    auto& port = root[bq::single("net") / bq::single("port")];
    BOOST_TEST(root.find(bq::any("net") / bq::any("port")) == &port);
    BOOST_TEST(root.at(bq::any("net")).payload() == 1);
    BOOST_TEST(root.at(bq::any("net")).children().size() == 2u);
    BOOST_TEST(root.children().size() == 3u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_path_creates_every_missing_level, Tree, map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    auto& c = root[bq::any("net") / bq::any("a") / bq::single("b") / bq::any("c")];
    BOOST_TEST(&root.at(bq::any("net") / bq::any("a") / bq::any("b") / bq::any("c")) == &c);
    BOOST_TEST(root.at(bq::any("net") / bq::any("a")).children().size() == 1u);
    BOOST_TEST(&root[bq::any("net") / bq::any("a") / bq::single("b") / bq::any("c")] == &c);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_created_entry_goes_at_the_end, Tree, sequence_map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    auto& dns = root[bq::single("dns")];
    BOOST_TEST(std::prev(root.children().end())->first == "dns");
    BOOST_TEST(&std::prev(root.children().end())->second == &dns);
}

BOOST_AUTO_TEST_CASE(any_reaches_one_of_several_duplicates_without_creating) {
    auto root = make_config_sample();
    auto const payload = root[bq::any("item")].payload();
    BOOST_TEST((payload == 10 || payload == 11));
    BOOST_TEST(root.children().size() == 4u);
}

BOOST_AUTO_TEST_CASE(single_throws_ambiguous_on_duplicates_and_creates_nothing_there) {
    auto root = make_config_sample();
    BOOST_TEST(fails_with([&] { root[bq::single("item")]; }, 0, bq::resolution_errc::ambiguous));
    BOOST_TEST(fails_with(
        [&] { root[bq::any("net") / bq::single("timeout") / bq::single("x") / bq::nth(0)]; }, 3,
        bq::resolution_errc::out_of_range));
    add_entry(root.at(bq::any("net")), "timeout", 31);
    BOOST_TEST(fails_with([&] { root[bq::any("net") / bq::single("timeout") / bq::any("x")]; }, 1,
                          bq::resolution_errc::ambiguous));
    auto expected = make_config_sample();
    add_entry(expected.at(bq::any("net") / bq::any("timeout")), "x", 0);
    add_entry(expected.at(bq::any("net")), "timeout", 31);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(nth_with_a_key_never_creates) {
    auto root = make_config_sample();
    BOOST_TEST(fails_with([&] { root[bq::nth("dns", 0)]; }, 0, bq::resolution_errc::missing));
    BOOST_TEST(fails_with([&] { root[bq::nth("item", 2)]; }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(root[bq::nth("item", -1)].payload() == 11);
    BOOST_TEST(&root[bq::nth("net", 0)] == &root.at(bq::single("net")));
    BOOST_TEST(&root[bq::nth("net", -1)] == &root.at(bq::single("net")));
    BOOST_TEST(fails_with([&] { root[bq::nth("net", 1)]; }, 0, bq::resolution_errc::out_of_range));
    BOOST_TEST(fails_with([&] { root[bq::nth("net", 0) / bq::nth("timeout", -2)]; }, 1,
                          bq::resolution_errc::out_of_range));
    BOOST_TEST((root == make_config_sample()));
}

BOOST_AUTO_TEST_CASE(nth_below_a_created_entry_fails_and_keeps_the_created_prefix) {
    auto root = make_config_sample();
    BOOST_TEST(fails_with([&] { root[bq::any("dns") / bq::nth(0)]; }, 1,
                          bq::resolution_errc::out_of_range));
    auto expected = make_config_sample();
    auto& dns = add_entry(expected, "dns", 0);
    BOOST_TEST((root == expected));
    BOOST_TEST(fails_with([&] { root[bq::any("dns") / bq::any("a") / bq::nth("b", -1)]; }, 2,
                          bq::resolution_errc::missing));
    add_entry(dns, "a", 0);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(a_created_tree_uses_the_parent_allocator) {
    std::pmr::unsynchronized_pool_resource arena;
    bq::pmr::assoc_tree<std::string, int> root(&arena);
    auto& b = root[bq::any("a") / bq::any("b")];
    BOOST_TEST(b.get_allocator().resource() == &arena);
    BOOST_TEST(root.at(bq::any("a")).get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(assigning_through_subscript_creates_or_replaces, Tree,
                              map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    Tree port(8080);
    port[bq::any("tls")].payload() = 443;
    root[bq::any("net") / bq::any("port")] = port;
    BOOST_TEST((root.at(bq::any("net") / bq::any("port")) == port));
    BOOST_TEST(root.at(bq::any("net")).children().size() == 2u);
    root[bq::any("net")] = Tree(7);
    BOOST_TEST(root.at(bq::any("net")).payload() == 7);
    BOOST_TEST(root.at(bq::any("net")).children().empty());
    BOOST_TEST(root.children().size() == 2u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(assigning_through_subscript_replaces_a_list_child, Tree, list_trees) {
    auto root = make_list_sample<Tree>();
    root[bq::nth(1)] = Tree(9);
    BOOST_TEST(root.at(bq::nth(1)).payload() == 9);
    BOOST_TEST(root.at(bq::nth(1)).children().empty());
    BOOST_TEST(root.children().size() == 3u);
}

BOOST_AUTO_TEST_CASE(append_and_prepend_add_an_entry_with_a_duplicate_key) {
    auto root = make_config_sample();
    auto& last = root[bq::append("item")];
    auto& first = root[bq::prepend("item")];
    BOOST_TEST(root.children().size() == 6u);
    BOOST_TEST(&root.children().front().second == &first);
    BOOST_TEST(&root.children().back().second == &last);
    BOOST_TEST(root.children().front().first == "item");
    BOOST_TEST(root.children().back().first == "item");
    BOOST_TEST(root.at(bq::nth("item", 1)).payload() == 10);
    BOOST_TEST(last.payload() == 0);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(append_adds_an_entry_with_a_new_key, Tree, map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    auto& dns = root[bq::append("dns")];
    BOOST_TEST(root.find(bq::single("dns")) == &dns);
    auto& y = root[bq::any("net") / bq::append("x") / bq::append("y")];
    BOOST_TEST(&root.at(bq::any("net") / bq::any("x") / bq::any("y")) == &y);
    BOOST_TEST(root.children().size() == 3u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(append_with_an_existing_key_throws_exists_on_unique_keys, Tree,
                              unique_key_trees) {
    auto root = make_map_like_sample<Tree>();
    BOOST_TEST(fails_with([&] { root[bq::append("log")]; }, 0, bq::resolution_errc::exists));
    BOOST_TEST(fails_with([&] { root[bq::single("net") / bq::append("timeout") / bq::any("x")]; },
                          1, bq::resolution_errc::exists));
    BOOST_TEST((root == make_map_like_sample<Tree>()));
}

BOOST_AUTO_TEST_CASE(prepend_with_an_existing_key_throws_exists_on_an_ordered_map) {
    auto root = make_map_like_sample<ordered_map_tree>();
    BOOST_TEST(fails_with([&] { root[bq::prepend("net")]; }, 0, bq::resolution_errc::exists));
    auto& first = root[bq::prepend("dns")];
    BOOST_TEST(&root.children().front().second == &first);
    BOOST_TEST(root.children().front().first == "dns");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keyless_append_and_prepend_add_a_child_to_a_sequence, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    auto& last = root[bq::append()];
    BOOST_TEST(&root.children().back() == &last);
    auto& first = root[bq::prepend()];
    BOOST_TEST(&root.children().front() == &first);
    BOOST_TEST(root.children().size() == 5u);
    auto& nested = root[bq::nth(2) / bq::prepend() / bq::append()];
    BOOST_TEST(&root.at(bq::nth(2) / bq::nth(0) / bq::nth(0)) == &nested);
    BOOST_TEST(root.at(bq::nth(2) / bq::nth(1)).payload() == 21);
}

BOOST_AUTO_TEST_CASE(keyless_append_on_map_like_children_uses_a_value_initialised_key) {
    auto root = make_config_sample();
    auto& added = root[bq::append()];
    BOOST_TEST(root.children().back().first == "");
    BOOST_TEST(&root.children().back().second == &added);
    auto ordered = make_map_like_sample<ordered_map_tree>();
    auto& first = ordered[bq::prepend()];
    BOOST_TEST(ordered.children().front().first == "");
    BOOST_TEST(&ordered.children().front().second == &first);
    BOOST_TEST(fails_with([&] { ordered[bq::append()]; }, 0, bq::resolution_errc::exists));
}

BOOST_AUTO_TEST_CASE(a_resolution_error_names_the_exists_reason) {
    BOOST_TEST(std::string(bq::resolution_error(2, bq::resolution_errc::exists).what()) ==
               "bq::resolution_error: exists at depth 2");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_throwing_payload_keeps_the_entries_created_before_it, Tree,
                              fragile_trees) {
    Tree original(fragile(0));
    original[bq::append("net")].payload() = fragile(1);
    for (int failing = 0; failing < 3; ++failing) {
        auto root = original;
        fragile::constructions_left = failing;
        BOOST_CHECK_THROW((root[bq::any("net") / bq::append("a") / bq::any("b") / bq::single("c")]),
                          std::runtime_error);
        fragile::constructions_left = -1;
        auto expected = original;
        auto* tip = &expected.at(bq::any("net"));
        char const* const created[] = {"a", "b"};
        for (int level = 0; level < failing; ++level) {
            tip = &add_entry(*tip, created[level], fragile(0));
        }
        BOOST_TEST((root == expected));
    }
    auto root = original;
    BOOST_TEST(root[bq::any("net") / bq::append("a") / bq::any("b")].children().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_throwing_payload_keeps_the_entries_created_before_it_in_a_list_tree,
                              fragile_list, fragile_lists) {
    fragile_list list(fragile(0), {fragile_list(fragile(1))});
    fragile::constructions_left = 1;
    BOOST_CHECK_THROW((list[bq::nth(0) / bq::prepend() / bq::append()]), std::runtime_error);
    fragile::constructions_left = -1;
    BOOST_TEST(list.children().size() == 1u);
    BOOST_TEST(list.at(bq::nth(0)).payload().value == 1);
    BOOST_TEST(list.at(bq::nth(0)).children().size() == 1u);
    BOOST_TEST(list.at(bq::nth(0) / bq::nth(0)).children().empty());
}

BOOST_AUTO_TEST_CASE(failures_before_the_first_insertion_change_nothing) {
    auto root = make_config_sample();
    BOOST_TEST(fails_with([&] { root[bq::single("item") / bq::any("x")]; }, 0,
                          bq::resolution_errc::ambiguous));
    BOOST_TEST(fails_with([&] { root[bq::any("net") / bq::nth("x", 0) / bq::any("y")]; }, 1,
                          bq::resolution_errc::missing));
    using fragile_tree = bq::assoc_tree<std::string, fragile>;
    fragile_tree fragile_root(fragile(0));
    fragile::constructions_left = 0;
    BOOST_CHECK_THROW((fragile_root[bq::any("a") / bq::any("b")]), std::runtime_error);
    fragile::constructions_left = -1;
    BOOST_TEST(fragile_root.children().empty());
    BOOST_TEST((root == make_config_sample()));
}

BOOST_AUTO_TEST_CASE(allocation_failure_after_an_insertion_keeps_the_created_prefix) {
    using pmr_tree = bq::pmr::assoc_tree<std::pmr::string, int>;
    auto const path = bq::any("a") / bq::any("b") / bq::any("c");
    auto const created_depth = [](pmr_tree const& root) {
        std::size_t depth = 0;
        for (auto const* tree = &root; !tree->children().empty();
             tree = &tree->children().begin()->second) {
            BOOST_TEST(tree->children().size() == 1u);
            ++depth;
        }
        return depth;
    };
    bool failed_after_an_insertion = false;
    for (std::size_t budget = 0;; ++budget) {
        budget_resource resource(budget);
        pmr_tree root(0, &resource);
        try {
            root[path].payload() = 7;
        } catch (std::bad_alloc const&) {
            auto const depth = created_depth(root);
            BOOST_TEST(depth < 3u);
            failed_after_an_insertion = failed_after_an_insertion || depth > 0;
            continue;
        }
        BOOST_TEST(root.at(path).payload() == 7);
        break;
    }
    BOOST_TEST(failed_after_an_insertion);
}

BOOST_AUTO_TEST_CASE(prepend_into_node_based_children_does_not_move_existing_entries) {
    bq::assoc_tree<std::string, throwing_move_assignment> root;
    auto& first = root.children().emplace_back("a", throwing_move_assignment(1)).second;
    auto& second = root.children().emplace_back("b", throwing_move_assignment(2)).second;

    auto& created = root[bq::prepend("c")];
    BOOST_TEST(&root.children()[0].second == &created);
    BOOST_TEST(&root.children()[1].second == &first);
    BOOST_TEST(&root.children()[2].second == &second);
    BOOST_TEST(first.payload().value == 1);
    BOOST_TEST(second.payload().value == 2);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(erase_removes_the_entry_selected_by_the_last_segment, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(root.erase(bq::nth(1) / bq::nth(0)));
    BOOST_TEST(root.at(bq::nth(1)).children().size() == 1u);
    BOOST_TEST(root.at(bq::nth(1) / bq::nth(0)).payload() == 22);
    BOOST_TEST(root.erase(bq::nth(-1)));
    BOOST_TEST(root.children().size() == 2u);
    BOOST_TEST(root.at(bq::nth(-1)).payload() == 2);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(erase_after_composing_with_empty_path_erases_the_selected_entry, Tree,
                              list_trees) {
    auto root = make_list_sample<Tree>();
    BOOST_TEST(root.erase(bq::nth(1) / bq::self / bq::nth(0) / bq::self));
    BOOST_TEST(root.at(bq::nth(1)).children().size() == 1u);
    BOOST_TEST(root.at(bq::nth(1) / bq::nth(0)).payload() == 22);
    BOOST_TEST(!root.erase(bq::self / bq::nth(5)));
    static_assert(!erasable<Tree&, bq::path<>>);
    static_assert(!erasable<Tree&, decltype(bq::self / bq::self)>);
    static_assert(!erasable<config_tree&, decltype(bq::self)>);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(erase_works_on_map_like_children, Tree, map_like_trees) {
    auto root = make_map_like_sample<Tree>();
    BOOST_TEST(root.erase(bq::single("net") / bq::any("timeout")));
    BOOST_TEST(root.at(bq::any("net")).children().empty());
    BOOST_TEST(root.erase(bq::any("log")));
    BOOST_TEST(root.find(bq::any("log")) == nullptr);
    BOOST_TEST(root.children().size() == 1u);
}

BOOST_AUTO_TEST_CASE(erase_with_any_removes_one_of_several_duplicates) {
    auto root = make_config_sample();
    BOOST_TEST(root.erase(bq::any("item")));
    BOOST_TEST(root.children().size() == 3u);
    BOOST_TEST(root.find(bq::single("item")) != nullptr);
    BOOST_TEST(root.erase(bq::nth("item", 0)));
    BOOST_TEST(root.find(bq::any("item")) == nullptr);
}

BOOST_AUTO_TEST_CASE(erase_returns_false_on_a_miss_at_any_depth) {
    auto root = make_config_sample();
    BOOST_TEST(!root.erase(bq::any("dns")));
    BOOST_TEST(!root.erase(bq::any("dns") / bq::any("x")));
    BOOST_TEST(!root.erase(bq::any("net") / bq::any("port")));
    BOOST_TEST(!root.erase(bq::single("item")));
    BOOST_TEST(!root.erase(bq::single("item") / bq::any("x")));
    BOOST_TEST(!root.erase(bq::nth(4)));
    BOOST_TEST(!root.erase(bq::nth(-5) / bq::nth(0)));
    BOOST_TEST(!root.erase(bq::nth("item", 2)));
    BOOST_TEST(!root.erase(bq::any("net") / bq::nth(1)));
    BOOST_TEST(!root.erase(bq::any("net") / bq::nth("timeout", -2)));
    add_entry(root.at(bq::any("net")), "timeout", 31);
    BOOST_TEST(!root.erase(bq::any("net") / bq::single("timeout")));
    auto expected = make_config_sample();
    add_entry(expected.at(bq::any("net")), "timeout", 31);
    BOOST_TEST((root == expected));
}

BOOST_AUTO_TEST_CASE(modifying_existing_entries_with_a_single_segment_copies_no_key) {
    auto root = make_counted_sample();
    auto const segment = bq::single(counted_key(2));
    BOOST_TEST(copies_during([&] { root[segment].payload() = 9; }) == 0);
    BOOST_TEST(root.at(segment).payload() == 9);
    BOOST_TEST(copies_during([&] { BOOST_TEST(root.erase(segment)); }) == 0);
    BOOST_TEST(root.find(segment) == nullptr);
}

BOOST_AUTO_TEST_CASE(modifying_with_a_one_segment_path_costs_the_same_as_its_segment) {
    auto root = make_counted_sample();
    auto const p = bq::path(bq::single(counted_key(2)));
    BOOST_TEST(copies_during([&] { root[p].payload() = 9; }) == 0);
    BOOST_TEST(root.at(p).payload() == 9);
    BOOST_TEST(copies_during([&] { BOOST_TEST(root.erase(p)); }) == 0);
    BOOST_TEST(root.find(p) == nullptr);
}

BOOST_AUTO_TEST_CASE(owning_string_keys_work_where_a_comparator_rejects_views) {
    pointer_only_tree root(0);
    root[bq::single(std::string("net")) / bq::append(std::string("port"))].payload() = 80;
    BOOST_TEST(
        root.at(bq::single(std::string("net")) / bq::single(std::string("port"))).payload() == 80);
    char const* const pointer = "net";
    BOOST_TEST(root.find(bq::single_segment<char const*>(pointer)) != nullptr);
    BOOST_TEST(root.erase(bq::single(std::string("net"))));
    BOOST_TEST(root.children().empty());
}

BOOST_AUTO_TEST_SUITE_END()
