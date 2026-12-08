#include <bq/allocator.hpp>
#include <bq/compact_vector.hpp>
#include <bq/doc.hpp>
#include <bq/flexarray.hpp>

#include "arena_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <memory_resource>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using bq::detail::doc::key_equal;
using bq::detail::doc::key_hash;

std::size_t destroyed_sentinels = 0;

// ADR 0061: a skipped walk runs no element destructor.
struct sentinel_payload {
    ~sentinel_payload() { ++destroyed_sentinels; }
    bool operator==(sentinel_payload const&) const = default;
};

std::size_t live_counted = 0;

struct counted_payload {
    counted_payload() { ++live_counted; }
    counted_payload(counted_payload const&) { ++live_counted; }
    ~counted_payload() { --live_counted; }
    bool operator==(counted_payload const&) const = default;
};

} // namespace

namespace bq::pmr {

template <>
inline constexpr bool releasable<sentinel_payload> = true;

} // namespace bq::pmr

namespace {

using bq::test::heap_key_doc;
using sentinel_doc = bq::pmr::assoc_tree<std::pmr::string, sentinel_payload, key_hash, key_equal>;
using counted_doc = bq::pmr::assoc_tree<std::pmr::string, counted_payload, key_hash, key_equal>;

// MSVC debug builds give each std::string a heap-allocated container proxy.
#if defined(_MSVC_STL_VERSION) && _ITERATOR_DEBUG_LEVEL > 0
constexpr std::size_t heap_blocks_per_string_key = 2;
#else
constexpr std::size_t heap_blocks_per_string_key = 1;
#endif

static_assert(bq::pmr::releasable<bq::pmr::doc::children_type>);
static_assert(!bq::pmr::releasable<bq::doc::children_type>);
static_assert(!bq::pmr::releasable<heap_key_doc::children_type>);
static_assert(bq::pmr::releasable<std::pmr::string>);
static_assert(!bq::pmr::releasable<std::string>);
static_assert(bq::pmr::releasable<sentinel_payload>);

static_assert(bq::pmr::releasable<int>);
static_assert(!bq::pmr::releasable<counted_payload>);
static_assert(bq::pmr::releasable<bq::pmr::doc>);
static_assert(!bq::pmr::releasable<bq::doc>);
static_assert(bq::pmr::releasable<sentinel_doc::children_type>);
static_assert(!bq::pmr::releasable<counted_doc::children_type>);
static_assert(bq::pmr::releasable<bq::pmr::flexarray<std::byte>>);
static_assert(!bq::pmr::releasable<bq::flexarray<std::byte>>);
static_assert(bq::pmr::releasable<std::pmr::vector<int>>);
static_assert(!bq::pmr::releasable<std::pmr::vector<std::pmr::string>>);
static_assert(!bq::pmr::releasable<std::vector<int>>);
static_assert(bq::pmr::releasable<bq::compact_vector<int, std::pmr::polymorphic_allocator<int>>>);
static_assert(!bq::pmr::releasable<bq::compact_vector<int>>);
static_assert(
    !bq::pmr::releasable<
        bq::compact_vector<std::pmr::string, std::pmr::polymorphic_allocator<std::pmr::string>>>);
static_assert(bq::pmr::releasable<
              bq::ordered_multimap<int, int, std::hash<int>, std::equal_to<int>,
                                   std::pmr::polymorphic_allocator<std::pair<int const, int>>>>);
static_assert(!bq::pmr::releasable<bq::ordered_multimap<int, int>>);

template <class Tree>
std::size_t fill(Tree& tree, int width, int depth) {
    std::size_t added = 0;
    for (int i = 0; i < width; ++i) {
        auto& child = tree.children().emplace_back(std::string(40, char('a' + i))).second;
        ++added;
        if constexpr (std::is_same_v<typename Tree::payload_type, bq::pmr::flexarray<std::byte>>) {
            child.payload().resize(100);
        }
        if (depth > 1) {
            added += fill(child, width, depth - 1);
        }
    }
    return added;
}

std::size_t sentinels_destroyed_with(std::pmr::memory_resource* resource) {
    destroyed_sentinels = 0;
    {
        sentinel_doc tree{std::pmr::polymorphic_allocator<>(resource)};
        fill(tree, 20, 2);
        destroyed_sentinels = 0;
    }
    return destroyed_sentinels;
}

constexpr std::size_t sentinel_entries = 1 + 20 + 20 * 20;

class overriding_monotonic : public std::pmr::monotonic_buffer_resource {
public:
    std::size_t deallocations = 0;

protected:
    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) override {
        ++deallocations;
        monotonic_buffer_resource::do_deallocate(p, bytes, alignment);
    }
};

} // namespace

BOOST_AUTO_TEST_SUITE(destructor_skip)

BOOST_AUTO_TEST_CASE(a_monotonic_arena_skips_the_walk_below_the_root) {
    bq::test::arena arena;
    BOOST_TEST(sentinels_destroyed_with(&arena.resource) == 1u);
}

BOOST_AUTO_TEST_CASE(other_resources_keep_the_walk) {
    bq::test::counting_resource counting;
    BOOST_TEST(sentinels_destroyed_with(&counting) == sentinel_entries);
    BOOST_TEST(counting.live() == 0u);
    BOOST_TEST(sentinels_destroyed_with(std::pmr::new_delete_resource()) == sentinel_entries);
    std::pmr::unsynchronized_pool_resource pool;
    BOOST_TEST(sentinels_destroyed_with(&pool) == sentinel_entries);
}

BOOST_AUTO_TEST_CASE(a_derived_monotonic_resource_keeps_the_walk_and_its_deallocations) {
    overriding_monotonic resource;
    BOOST_TEST(sentinels_destroyed_with(&resource) == sentinel_entries);
    resource.deallocations = 0;
    {
        bq::pmr::doc tree{std::pmr::polymorphic_allocator<>(&resource)};
        fill(tree, 8, 2);
    }
    BOOST_TEST(resource.deallocations > 64u);
}

BOOST_AUTO_TEST_CASE(a_pmr_document_in_a_monotonic_arena_is_destroyed_without_the_heap) {
    bq::test::arena arena;
    auto* tree = new bq::pmr::doc(arena.allocator());
    BOOST_TEST(fill(*tree, 8, 4) == 8u + 64u + 512u + 4096u);
    bq::test::new_calls_scope counting;
    delete tree;
    auto const calls = counting.calls();
    BOOST_TEST(calls.plain_new + calls.aligned_new == 0u);
    BOOST_TEST(calls.plain_delete + calls.aligned_delete == 1u);
}

BOOST_AUTO_TEST_CASE(std_string_keys_in_a_monotonic_arena_keep_the_walk) {
    bq::test::arena arena;
    auto* tree = new heap_key_doc(arena.allocator());
    auto const entries = fill(*tree, 8, 3);
    bq::test::new_calls_scope counting;
    delete tree;
    auto const calls = counting.calls();
    BOOST_TEST(calls.plain_delete + calls.aligned_delete ==
               entries * heap_blocks_per_string_key + 1);
}

BOOST_AUTO_TEST_CASE(a_user_payload_with_a_destructor_keeps_the_walk) {
    live_counted = 0;
    {
        bq::test::arena arena;
        {
            counted_doc tree{arena.allocator()};
            fill(tree, 8, 3);
            BOOST_TEST(live_counted == 1u + 8u + 64u + 512u);
        }
        BOOST_TEST(live_counted == 0u);
    }
}

BOOST_AUTO_TEST_CASE(a_descendant_moved_out_of_an_arena_document_outlives_the_arena) {
    bq::pmr::doc kept{std::pmr::polymorphic_allocator<>(std::pmr::new_delete_resource())};
    {
        std::pmr::monotonic_buffer_resource arena;
        bq::pmr::doc tree{std::pmr::polymorphic_allocator<>(&arena)};
        fill(tree, 4, 3);
        kept.children().emplace_back("moved", std::move(tree.children().begin()->second));
        kept.children().emplace_back("copied", tree.children().back().second);
    }
    auto const& moved = kept.children().begin()->second;
    BOOST_TEST(moved.get_allocator().resource() == std::pmr::new_delete_resource());
    BOOST_TEST(moved.children().size() == 4u);
    BOOST_TEST(moved.children().begin()->second.payload().size() == 100u);
    BOOST_TEST(moved.children().begin()->second.children().size() == 4u);
    BOOST_TEST(kept.children().back().second.children().size() == 4u);
}

BOOST_AUTO_TEST_CASE(a_heap_descendant_moved_into_an_arena_document_is_copied_into_the_arena) {
    bq::test::arena arena;
    bq::pmr::doc outer{arena.allocator()};
    {
        bq::pmr::doc inner{std::pmr::polymorphic_allocator<>(std::pmr::new_delete_resource())};
        fill(inner, 4, 3);
        outer.children().emplace_back("from-heap", std::move(inner));
    }
    auto const& moved = outer.children().begin()->second;
    BOOST_TEST(moved.children().size() == 4u);
    bq::test::check_resource(moved, &arena.resource);
}

BOOST_AUTO_TEST_SUITE_END()
