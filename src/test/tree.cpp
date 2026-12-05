#include <bq/compact_vector.hpp>
#include <bq/tree.hpp>

#include "support.hpp"

#include <boost/core/demangle.hpp>
#include <boost/test/unit_test.hpp>

#include <concepts>
#include <forward_list>
#include <list>
#include <map>
#include <memory_resource>
#include <string>
#include <tuple>
#include <type_traits>
#include <typeinfo>
#include <unordered_map>
#include <variant>
#include <vector>

namespace {

template <class T>
using string_map = std::map<std::string, T>;

template <class T>
using string_hash_map = std::unordered_map<std::string, T>;

template <class T>
using pmr_vector = std::pmr::vector<T>;

template <class T>
using pmr_compact_vector = bq::compact_vector<T, std::pmr::polymorphic_allocator<T>>;

template <class T>
using pmr_map = std::pmr::map<std::pmr::string, T>;

using inline_trees = std::tuple<bq::tree<int, std::vector>, bq::tree<int, bq::compact_vector>,
                                bq::tree<int, std::list>, bq::tree<int, std::forward_list>,
                                bq::tree<int, string_map>, bq::tree<int, string_hash_map>>;

template <class Payload>
concept valid_payload = requires { typename bq::tree<Payload>; };

static_assert(valid_payload<int>);
static_assert(!valid_payload<void>);
static_assert(!valid_payload<int&>);

static_assert(std::is_nothrow_move_constructible_v<bq::tree<int>>);

struct throwing_move {
    throwing_move() = default;
    throwing_move(throwing_move const&) = default;
    throwing_move(throwing_move&&) noexcept(false) {}
};

static_assert(!std::is_nothrow_move_constructible_v<bq::tree<throwing_move, std::vector>>);

using int_tree = bq::tree<int>;
static_assert(std::is_same_v<decltype(std::declval<int_tree&>().payload()), int&>);
static_assert(std::is_same_v<decltype(std::declval<int_tree const&>().payload()), int const&>);
static_assert(std::is_same_v<decltype(std::declval<int_tree&&>().payload()), int&&>);
static_assert(
    std::is_same_v<decltype(std::declval<int_tree&>().children()), std::vector<int_tree>&>);

static_assert(std::uses_allocator_v<bq::tree<std::pmr::string, pmr_vector>,
                                    std::pmr::polymorphic_allocator<>>);
static_assert(std::uses_allocator_v<bq::tree<std::pmr::string, pmr_compact_vector>,
                                    std::pmr::polymorphic_allocator<>>);
static_assert(
    !std::uses_allocator_v<bq::tree<int, bq::compact_vector>, std::pmr::polymorphic_allocator<>>);
static_assert(!std::uses_allocator_v<bq::tree<int>, std::pmr::polymorphic_allocator<>>);

template <class Tree>
Tree make_sample() {
    Tree root(1);
    auto& child = bq::test::add_child(root.children(), 2);
    bq::test::add_child(child.children(), 3);
    bq::test::add_child(root.children(), 4);
    return root;
}

template <class Tree>
Tree& first_child(Tree& tree) {
    auto& element = *tree.children().begin();
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(element)>, Tree>) {
        return element;
    } else {
        return element.second;
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(tree)

BOOST_AUTO_TEST_CASE_TEMPLATE(default_tree_has_value_initialized_payload_and_no_children, Tree,
                              inline_trees) {
    Tree tree;
    BOOST_TEST(tree.payload() == 0);
    BOOST_TEST(tree.children().empty());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(children_nest, Tree, inline_trees) {
    auto root = make_sample<Tree>();
    BOOST_TEST(root.payload() == 1);
    BOOST_TEST(bq::test::count(root.children()) == 2u);

    std::size_t total = 0;
    int sum = 0;
    auto visit = [&](auto& self, Tree const& node) -> void {
        ++total;
        sum += node.payload();
        for (auto const& element : node.children()) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(element)>, Tree>) {
                self(self, element);
            } else {
                self(self, element.second);
            }
        }
    };
    visit(visit, root);
    BOOST_TEST(total == 4u);
    BOOST_TEST(sum == 10);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(copy_is_deep, Tree, inline_trees) {
    auto original = make_sample<Tree>();
    auto copy = original;
    BOOST_TEST((copy == original));

    first_child(copy).payload() = 42;
    BOOST_TEST((copy != original));
    BOOST_TEST(first_child(original).payload() != 42);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(move_transfers_children, Tree, inline_trees) {
    auto original = make_sample<Tree>();
    auto const expected = original;
    auto moved = std::move(original);
    BOOST_TEST((moved == expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(swap_exchanges_payload_and_children, Tree, inline_trees) {
    auto a = make_sample<Tree>();
    Tree b(7);
    auto const a_before = a;
    auto const b_before = b;

    swap(a, b);
    BOOST_TEST((a == b_before));
    BOOST_TEST((b == a_before));

    a.swap(b);
    BOOST_TEST((a == a_before));
    BOOST_TEST((b == b_before));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(equality_compares_payload_and_children, Tree, inline_trees) {
    BOOST_TEST((Tree(1) == Tree(1)));
    BOOST_TEST((Tree(1) != Tree(2)));

    auto with_child = Tree(1);
    bq::test::add_child(with_child.children(), 2);
    BOOST_TEST((with_child != Tree(1)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(warns_when_move_may_throw, Tree, inline_trees) {
    BOOST_WARN_MESSAGE(std::is_nothrow_move_constructible_v<Tree>,
                       boost::core::demangle(typeid(Tree).name())
                           << " may throw on move; a growing std::vector of it copies subtrees");
}

BOOST_AUTO_TEST_CASE(nested_braced_initialization) {
    int_tree tree{1, {int_tree{2}, int_tree{3, {int_tree{4}}}}};
    BOOST_TEST(tree.children().size() == 2u);
    BOOST_TEST(tree.children()[1].children()[0].payload() == 4);
}

BOOST_AUTO_TEST_CASE(empty_payload_takes_no_space) {
    BOOST_TEST(sizeof(bq::tree<std::monostate>) == sizeof(std::vector<int>));
}

BOOST_AUTO_TEST_CASE(compact_vector_children_take_at_least_one_word_less) {
    BOOST_TEST(sizeof(bq::tree<std::monostate, bq::compact_vector>) <=
               sizeof(bq::tree<std::monostate>) - sizeof(void*));
    BOOST_TEST(sizeof(bq::tree<std::monostate, bq::compact_vector>) == 2 * sizeof(void*));
}

BOOST_AUTO_TEST_CASE(compact_vector_children_nest_in_braced_initialization) {
    using compact_tree = bq::tree<int, bq::compact_vector>;
    compact_tree tree{1, {compact_tree{2}, compact_tree{3, {compact_tree{4}}}}};
    BOOST_TEST(tree.children().size() == 2u);
    BOOST_TEST(tree.children()[1].children()[0].payload() == 4);
}

BOOST_AUTO_TEST_CASE(sequence_trees_convert_in_order_with_exact_reserve) {
    using source_tree = bq::tree<int>;
    using target_tree = bq::tree<long>;
    source_tree const source{1, {source_tree{2}, source_tree{3, {source_tree{4}}}, source_tree{5}}};
    target_tree const converted(source);
    target_tree const expected{1,
                               {target_tree{2}, target_tree{3, {target_tree{4}}}, target_tree{5}}};
    BOOST_TEST((converted == expected));
    BOOST_TEST(converted.children().capacity() == 3u);
    static_assert(!std::is_convertible_v<source_tree const&, target_tree>);
    static_assert(!std::constructible_from<bq::tree<int, string_map>, source_tree const&>);
    static_assert(!std::constructible_from<source_tree, bq::tree<int, string_map> const&>);

    std::pmr::monotonic_buffer_resource arena;
    using pmr_tree = bq::tree<long, pmr_vector>;
    pmr_tree const in_arena(source, std::pmr::polymorphic_allocator<>(&arena));
    BOOST_TEST(in_arena.children().get_allocator().resource() == &arena);
    BOOST_TEST(in_arena.children()[1].children().get_allocator().resource() == &arena);
    BOOST_TEST(in_arena.children()[1].children()[0].payload() == 4);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(tree_allocator)

using pmr_sequence_trees = std::tuple<bq::tree<std::pmr::string, pmr_vector>,
                                      bq::tree<std::pmr::string, pmr_compact_vector>>;
using pmr_int_trees = std::tuple<bq::tree<int, pmr_vector>, bq::tree<int, pmr_compact_vector>>;
using pmr_map_tree = bq::tree<std::pmr::string, pmr_map>;

BOOST_AUTO_TEST_CASE_TEMPLATE(memory_resource_reaches_every_child_and_payload, pmr_tree,
                              pmr_sequence_trees) {
    bq::test::counting_resource arena;
    pmr_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('a').c_str());
    root.children().emplace_back(bq::test::long_text('b').c_str(),
                                 typename pmr_tree::children_type{});
    auto& child = root.children()[0];
    child.children().emplace_back();

    BOOST_TEST(root.get_allocator().resource() == &arena);
    BOOST_TEST(root.payload().get_allocator().resource() == &arena);
    for (auto const& node : root.children()) {
        BOOST_TEST(node.get_allocator().resource() == &arena);
        BOOST_TEST(node.payload().get_allocator().resource() == &arena);
    }
    BOOST_TEST(child.children()[0].get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(memory_resource_reaches_map_children) {
    bq::test::counting_resource arena;
    pmr_map_tree root(std::pmr::polymorphic_allocator<>{&arena});
    auto& child = root.children()[bq::test::long_text('k').c_str()];
    child.children().try_emplace("x", bq::test::long_text('v').c_str());

    BOOST_TEST(child.get_allocator().resource() == &arena);
    auto const& grandchild = child.children().at("x");
    BOOST_TEST(grandchild.get_allocator().resource() == &arena);
    BOOST_TEST(grandchild.payload().get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(plain_copy_uses_default_resource, pmr_tree, pmr_sequence_trees) {
    bq::test::counting_resource arena;
    pmr_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('a').c_str());

    auto copy = root;
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.get_allocator().resource() == std::pmr::get_default_resource());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(allocator_extended_copy_uses_given_resource, pmr_tree,
                              pmr_sequence_trees) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('a').c_str());

    pmr_tree copy(root, &other);
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.get_allocator().resource() == &other);
    BOOST_TEST(copy.children()[0].payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(allocator_extended_move_steals_when_resources_match, pmr_tree,
                              pmr_sequence_trees) {
    bq::test::counting_resource arena;
    pmr_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('a').c_str());
    auto const* children_buffer = root.children().data();
    auto const* payload_buffer = root.children()[0].payload().data();

    pmr_tree moved(std::move(root), &arena);
    BOOST_TEST(moved.children().data() == children_buffer);
    BOOST_TEST(moved.children()[0].payload().data() == payload_buffer);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(allocator_extended_move_copies_when_resources_differ, pmr_tree,
                              pmr_sequence_trees) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('a').c_str());
    auto const expected = pmr_tree(root, &arena);

    pmr_tree moved(std::move(root), &other);
    BOOST_TEST((moved == expected));
    BOOST_TEST(moved.children()[0].payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(payload_without_allocator_is_left_alone, int_pmr_tree,
                              pmr_int_trees) {
    bq::test::counting_resource arena;
    int_pmr_tree root(5, &arena);
    root.children().emplace_back(6);
    BOOST_TEST(root.children()[0].payload() == 6);
    BOOST_TEST(root.children()[0].get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(arena_is_released_when_tree_is_destroyed, pmr_tree,
                              pmr_sequence_trees) {
    bq::test::counting_resource arena;
    {
        pmr_tree root(&arena);
        root.children().emplace_back(bq::test::long_text('a').c_str());
        root.children()[0].children().emplace_back(bq::test::long_text('b').c_str());
        BOOST_TEST(arena.live() > 0u);
    }
    BOOST_TEST(arena.live() == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
