#include <bq/boxed.hpp>

#include "support.hpp"

#include <bq/tree.hpp>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <deque>
#include <memory>
#include <memory_resource>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace mi = boost::multi_index;

template <class T>
using boxed_vector = bq::boxed<std::vector<T>>;

template <class T>
using boxed_deque = bq::boxed<std::deque<T>>;

template <class T>
using boxed_pair = bq::boxed<std::array<T, 2>>;

template <class T>
using pmr_boxed_vector = bq::boxed<std::pmr::vector<T>, std::pmr::polymorphic_allocator<>>;

struct first_of {
    using result_type = std::string;

    template <class Element>
    std::string const& operator()(Element const& element) const {
        return element.first;
    }
};

struct by_tag {};

template <class Element, class Allocator = std::allocator<Element>>
using ordered_hashed = mi::multi_index_container<
    Element, mi::indexed_by<mi::random_access<>, mi::hashed_non_unique<mi::tag<by_tag>, first_of>>,
    Allocator>;

template <class T>
using tagged_children = bq::boxed<ordered_hashed<std::pair<std::string, T>>>;

template <class T>
using pmr_tagged_children =
    bq::boxed<ordered_hashed<std::pair<std::string, T>,
                             std::pmr::polymorphic_allocator<std::pair<std::string, T>>>,
              std::pmr::polymorphic_allocator<>>;

static_assert(sizeof(bq::boxed<std::vector<int>>) == sizeof(void*));
static_assert(std::is_nothrow_move_constructible_v<bq::tree<int, boxed_vector>>);
static_assert(std::is_nothrow_move_constructible_v<bq::tree<int, tagged_children>>);

using vector_tree = bq::tree<int, boxed_vector>;
using pmr_tree = bq::tree<std::pmr::string, pmr_boxed_vector>;

} // namespace

BOOST_AUTO_TEST_SUITE(boxed)

BOOST_AUTO_TEST_CASE(leaf_is_one_pointer_plus_payload) {
    BOOST_TEST(sizeof(vector_tree) <= sizeof(void*) + sizeof(void*));
}

BOOST_AUTO_TEST_CASE(unallocated_box_equals_empty_box) {
    vector_tree unallocated(1);
    vector_tree emptied(1);
    emptied.children()->emplace_back(2);
    emptied.children()->clear();
    BOOST_TEST((unallocated == emptied));
}

BOOST_AUTO_TEST_CASE(const_access_to_unallocated_box_does_not_allocate) {
    bq::test::counting_resource arena;
    pmr_tree tree(&arena);
    auto const allocations = arena.allocations;

    pmr_tree const& view = tree;
    BOOST_TEST(view.children()->empty());
    BOOST_TEST((*view.children()).size() == 0u);
    BOOST_TEST(arena.allocations == allocations);

    tree.children()->emplace_back();
    BOOST_TEST(arena.allocations > allocations);
}

BOOST_AUTO_TEST_CASE(copy_is_deep) {
    vector_tree original(1);
    original.children()->emplace_back(2);
    auto copy = original;
    BOOST_TEST((copy == original));

    (*copy.children())[0].payload() = 42;
    BOOST_TEST((*original.children())[0].payload() == 2);
    BOOST_TEST((copy != original));
}

BOOST_AUTO_TEST_CASE(copy_assignment_handles_all_allocation_states) {
    vector_tree filled(1);
    filled.children()->emplace_back(2);
    vector_tree unallocated(1);

    vector_tree target(1);
    target = filled;
    BOOST_TEST((target == filled));
    target = filled;
    BOOST_TEST((target == filled));
    target = unallocated;
    BOOST_TEST((target == unallocated));
}

BOOST_AUTO_TEST_CASE(move_leaves_source_unallocated) {
    vector_tree original(1);
    original.children()->emplace_back(2);
    auto moved = std::move(original);
    BOOST_TEST(moved.children()->size() == 1u);
    BOOST_TEST(std::as_const(original).children()->empty());
}

BOOST_AUTO_TEST_CASE(move_assignment_supports_move_only_payloads) {
    using unique_tree = bq::tree<std::unique_ptr<int>, boxed_vector>;
    unique_tree source(std::make_unique<int>(1));
    source.children()->emplace_back(std::make_unique<int>(2));

    unique_tree target(std::make_unique<int>(3));
    target.children()->emplace_back(std::make_unique<int>(4));
    target = std::move(source);
    BOOST_TEST(*target.payload() == 1);
    BOOST_TEST(*(*target.children())[0].payload() == 2);
}

BOOST_AUTO_TEST_CASE(swap_exchanges_boxes) {
    vector_tree a(1);
    a.children()->emplace_back(2);
    vector_tree b(3);
    swap(a, b);
    BOOST_TEST(a.payload() == 3);
    BOOST_TEST(std::as_const(a).children()->empty());
    BOOST_TEST(b.children()->size() == 1u);
}

BOOST_AUTO_TEST_CASE(memory_resource_reaches_boxed_children) {
    bq::test::counting_resource arena;
    pmr_tree root(&arena);
    auto& child = root.children()->emplace_back(bq::test::long_text('a').c_str());
    child.children()->emplace_back(bq::test::long_text('b').c_str());

    BOOST_TEST(root.get_allocator().resource() == &arena);
    BOOST_TEST(root.children()->get_allocator().resource() == &arena);
    BOOST_TEST(child.payload().get_allocator().resource() == &arena);
    BOOST_TEST(child.children()->get_allocator().resource() == &arena);
    BOOST_TEST((*child.children())[0].payload().get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(arena_is_released_when_boxed_tree_is_destroyed) {
    bq::test::counting_resource arena;
    {
        pmr_tree root(&arena);
        root.children()->emplace_back(bq::test::long_text('a').c_str());
        BOOST_TEST(arena.live > 0u);
    }
    BOOST_TEST(arena.live == 0u);
}

BOOST_AUTO_TEST_CASE(plain_copy_uses_default_resource) {
    bq::test::counting_resource arena;
    pmr_tree root(&arena);
    root.children()->emplace_back(bq::test::long_text('a').c_str());

    auto copy = root;
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.get_allocator().resource() == std::pmr::get_default_resource());
    BOOST_TEST(copy.children()->get_allocator().resource() == std::pmr::get_default_resource());
}

BOOST_AUTO_TEST_CASE(allocator_extended_copy_uses_given_resource) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_tree root(&arena);
    root.children()->emplace_back(bq::test::long_text('a').c_str());

    pmr_tree copy(root, &other);
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.children()->get_allocator().resource() == &other);
    BOOST_TEST((*copy.children())[0].payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE(move_assignment_between_resources_copies_elements) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_tree source(&arena);
    source.children()->emplace_back(bq::test::long_text('a').c_str());
    auto const expected = pmr_tree(source, &arena);

    pmr_tree target(&other);
    target = std::move(source);
    BOOST_TEST((target == expected));
    BOOST_TEST(target.children()->get_allocator().resource() == &other);
    BOOST_TEST((*target.children())[0].payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE(deque_children_work_when_boxed) {
    bq::tree<int, boxed_deque> root(1);
    root.children()->emplace_back(2);
    root.children()->emplace_front(0);
    BOOST_TEST(root.children()->size() == 2u);
    BOOST_TEST(root.children()->front().payload() == 0);
}

BOOST_AUTO_TEST_CASE(fixed_size_children_work_when_boxed) {
    bq::tree<int, boxed_pair> root(1);
    (*root.children())[1].payload() = 2;
    (*(*root.children())[1].children())[0].payload() = 3;
    BOOST_TEST((*root.children())[0].payload() == 0);
    BOOST_TEST((*(*root.children())[1].children())[0].payload() == 3);
    BOOST_TEST((bq::tree<int, boxed_pair>(1) == bq::tree<int, boxed_pair>(1)));
}

BOOST_AUTO_TEST_CASE(multi_index_children_keep_order_and_duplicate_tags) {
    using tagged_tree = bq::tree<int, tagged_children>;
    tagged_tree root(0);
    root.children()->push_back({"a", tagged_tree(1)});
    root.children()->push_back({"b", tagged_tree(2)});
    root.children()->push_back({"a", tagged_tree(3)});

    BOOST_TEST(root.children()->size() == 3u);
    BOOST_TEST((*root.children())[2].second.payload() == 3);
    BOOST_TEST(root.children()->get<by_tag>().count("a") == 2u);

    auto copy = root;
    BOOST_TEST((copy == root));
}

BOOST_AUTO_TEST_CASE(memory_resource_reaches_multi_index_children) {
    using tagged_tree = bq::tree<std::pmr::string, pmr_tagged_children>;
    bq::test::counting_resource arena;
    tagged_tree root(&arena);
    root.children()->emplace_back("a", tagged_tree(bq::test::long_text('a').c_str(), &arena));

    BOOST_TEST(root.children()->get_allocator().resource() == &arena);
    auto const& child = (*root.children())[0].second;
    BOOST_TEST(child.payload().get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_SUITE_END()
