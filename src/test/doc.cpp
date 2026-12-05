#include <bq/doc.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <memory>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;


static_assert(std::is_same_v<bq::doc, bq::assoc_tree<std::string, bq::flexarray<std::byte>,
                                                     bq::doc::children_type::hasher,
                                                     bq::doc::children_type::key_equal>>);
static_assert(std::is_same_v<bq::doc::children_type::mapped_type, bq::doc>);
static_assert(std::is_same_v<bq::pmr::doc::children_type::mapped_type, bq::pmr::doc>);
static_assert(std::is_nothrow_move_constructible_v<bq::doc>);
static_assert(std::uses_allocator_v<bq::pmr::doc, std::pmr::polymorphic_allocator<>>);

using config_tree = bq::assoc_tree<std::string, int>;
using pmr_config_tree = bq::pmr::assoc_tree<std::pmr::string, std::pmr::string>;

static_assert(
    std::is_same_v<config_tree::children_type, bq::ordered_multimap<std::string, config_tree>>);
static_assert(std::is_same_v<bq::assoc_forest<std::string, int>, config_tree::children_type>);
static_assert(std::is_same_v<bq::pmr::assoc_forest<std::pmr::string, std::pmr::string>,
                             pmr_config_tree::children_type>);
static_assert(std::is_same_v<
              pmr_config_tree::children_type::allocator_type,
              std::pmr::polymorphic_allocator<std::pair<std::pmr::string const, pmr_config_tree>>>);

struct length_hash {
    std::size_t operator()(std::string const& key) const noexcept { return key.size(); }
};

using tuned_tree = bq::assoc_tree<std::string, int, length_hash, std::equal_to<std::string>,
                                  std::allocator<void>, bq::compact_vector, 4>;
static_assert(std::is_same_v<
              tuned_tree::children_type,
              bq::ordered_multimap<std::string, tuned_tree, length_hash, std::equal_to<std::string>,
                                   std::allocator<std::pair<std::string const, tuned_tree>>,
                                   bq::compact_vector, 4>>);
static_assert(std::is_same_v<bq::pmr::assoc_tree<std::string, int, length_hash,
                                                 std::equal_to<std::string>, bq::compact_vector, 4>,
                             bq::assoc_tree<std::string, int, length_hash, std::equal_to<std::string>,
                                            std::pmr::polymorphic_allocator<>, bq::compact_vector,
                                            4>>);

using vector_tree = bq::assoc_tree<std::string, int, std::hash<std::string>,
                                   std::equal_to<std::string>, std::allocator<void>, std::vector>;
static_assert(std::is_same_v<
              vector_tree::children_type,
              bq::ordered_multimap<std::string, vector_tree, std::hash<std::string>,
                                   std::equal_to<std::string>,
                                   std::allocator<std::pair<std::string const, vector_tree>>,
                                   std::vector>>);
static_assert(std::is_same_v<bq::assoc_forest<std::string, int, std::hash<std::string>,
                                              std::equal_to<std::string>, std::allocator<void>,
                                              std::vector>,
                             vector_tree::children_type>);
static_assert(std::is_same_v<bq::pmr::assoc_forest<std::pmr::string, int,
                                                   std::hash<std::pmr::string>,
                                                   std::equal_to<std::pmr::string>, std::vector>,
                             bq::pmr::assoc_tree<std::pmr::string, int, std::hash<std::pmr::string>,
                                                 std::equal_to<std::pmr::string>,
                                                 std::vector>::children_type>);

static_assert(std::is_nothrow_move_constructible_v<config_tree>);
static_assert(std::is_nothrow_move_constructible_v<pmr_config_tree>);
static_assert(std::uses_allocator_v<pmr_config_tree, std::pmr::polymorphic_allocator<>>);
static_assert(!std::uses_allocator_v<config_tree, std::pmr::polymorphic_allocator<>>);

config_tree make_sample() {
    config_tree root(1);
    auto& server = root.children().emplace_back("server", 2).second;
    server.children().emplace_back("port", 3);
    root.children().emplace_back("item", 4);
    root.children().emplace_back("item", 5);
    return root;
}

} // namespace

BOOST_AUTO_TEST_SUITE(doc)

BOOST_AUTO_TEST_CASE(payload_round_trips_at_a_path) {
    bq::doc root;
    root[bq::single("server"sv) / bq::single("port"sv)].put(8080);
    root.put(bq::single("name"sv), "barraquito");
    BOOST_TEST(root.as<int>(bq::single("server"sv) / bq::single("port"sv)) == 8080);
    BOOST_TEST(root.as<std::string>(bq::single("name"sv)) == "barraquito");
    BOOST_TEST(root.as<int>(bq::locator("server/port")) == 8080);
    BOOST_TEST(!root.as<int>(bq::single("name"sv), std::nullopt).has_value());
}

BOOST_AUTO_TEST_CASE(sub_documents_are_documents) {
    bq::doc root;
    root.put(bq::single("server"sv) / bq::single("port"sv), 8080);
    bq::doc& server = root.at(bq::single("server"sv));
    BOOST_TEST(server.as<int>(bq::single("port"sv)) == 8080);
    bq::doc const copy = server;
    BOOST_TEST(copy.as<int>(bq::single("port"sv)) == 8080);
}

BOOST_AUTO_TEST_CASE(children_may_share_a_key) {
    bq::doc root;
    root.put(bq::append("item"sv), 1);
    root.put(bq::append("item"sv), 2);
    BOOST_TEST(root.children().count("item") == 2u);
    BOOST_TEST(root.as<int>(bq::nth("item", -1)) == 2);
}

BOOST_AUTO_TEST_CASE(arena_reaches_keys_and_payloads) {
    bq::test::counting_resource arena;
    bq::pmr::doc root(&arena);
    root.put(bq::single("a long key that does not fit in a small string"sv), 42);
    auto const used = arena.live();
    BOOST_TEST(used >= 3u);
    BOOST_TEST(root.as<int>(bq::single("a long key that does not fit in a small string"sv)) == 42);
    auto const& [key, child] = root.children()[0];
    BOOST_TEST((key.get_allocator().resource() == &arena));
    BOOST_TEST((child.payload().get_allocator().resource() == &arena));
}

BOOST_AUTO_TEST_CASE(lookup_by_text_does_not_allocate) {
    auto const long_key = bq::test::long_text('k');
    std::pmr::monotonic_buffer_resource arena;
    bq::pmr::doc root(&arena);
    root.put(bq::single(std::string_view(long_key)) / bq::single("port"sv), 8080);

    bq::test::counting_resource fallback;
    bq::test::default_resource_scope const scope(&fallback);
    BOOST_TEST(root.children().contains(std::string_view(long_key)));
    BOOST_TEST(root.children().count(long_key) == 1u);
    BOOST_TEST(root.as<int>(bq::single(std::string_view(long_key)) / bq::single("port"sv)) == 8080);
    BOOST_TEST(root.as<int>(bq::locator(long_key + "/port")) == 8080);
    BOOST_TEST(fallback.allocations.empty());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(assoc_tree)

BOOST_AUTO_TEST_CASE(children_are_reached_by_key_and_by_position) {
    auto const root = make_sample();
    BOOST_TEST(root.children().size() == 3u);
    BOOST_TEST(root.children()[0].first == "server");
    BOOST_TEST(root.children().find("server")->second.children().at(0).second.payload() == 3);
    BOOST_TEST((root.children().find("missing") == root.children().end()));
}

BOOST_AUTO_TEST_CASE(children_may_share_a_key) {
    auto const root = make_sample();
    BOOST_TEST(root.children().count("item") == 2u);
    int sum = 0;
    for (auto const& [key, child] : root.children().equal_range("item")) {
        sum += child.payload();
    }
    BOOST_TEST(sum == 9);
    BOOST_TEST(root.children()[1].second.payload() == 4);
    BOOST_TEST(root.children()[2].second.payload() == 5);
}

BOOST_AUTO_TEST_CASE(copy_is_deep) {
    auto const original = make_sample();
    auto copy = original;
    BOOST_TEST((copy == original));

    copy.children().find("server")->second.children()[0].second.payload() = 42;
    BOOST_TEST((copy != original));
}

BOOST_AUTO_TEST_CASE(lookup_works_past_the_index_threshold) {
    tuned_tree root;
    for (int i = 0; i < 10; ++i) {
        root.children().emplace_back(std::string(static_cast<std::size_t>(i), 'k'), i);
    }
    for (int i = 0; i < 10; ++i) {
        auto const found = root.children().find(std::string(static_cast<std::size_t>(i), 'k'));
        BOOST_REQUIRE((found != root.children().end()));
        BOOST_TEST(found->second.payload() == i);
    }
}

BOOST_AUTO_TEST_CASE(order_container_is_passed_to_the_children) {
    auto const root = std::make_unique<vector_tree>(1);
    auto& server = root->children().emplace_back("server", 2).second;
    server.children().emplace_back("port", 3);
    for (int i = 0; i < 20; ++i) {
        root->children().emplace_back("item", 10 + i);
    }
    BOOST_TEST(root->at(bq::locator("server/port")).payload() == 3);
    BOOST_TEST(root->at(bq::nth("item", -1)).payload() == 29);
    BOOST_TEST(root->children().find("server")->second.children()[0].first == "port");

    vector_tree const copy = *root;
    BOOST_TEST(copy.children().size() == 21u);
    BOOST_TEST(copy.at(bq::locator("server/port")).payload() == 3);
    BOOST_TEST(&copy.at(bq::locator("server/port")) != &root->at(bq::locator("server/port")));
    BOOST_TEST(copy.children().count("item") == 20u);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(assoc_tree_allocator)

BOOST_AUTO_TEST_CASE(memory_resource_reaches_keys_payloads_and_nested_entries) {
    bq::test::counting_resource arena;
    pmr_config_tree root(bq::test::long_text('r').c_str(), &arena);
    auto& child =
        root.children()
            .emplace_back(bq::test::long_text('k').c_str(), bq::test::long_text('v').c_str())
            .second;
    auto& grandchild =
        child.children()
            .emplace_back(bq::test::long_text('x').c_str(), bq::test::long_text('y').c_str())
            .second;

    BOOST_TEST(root.get_allocator().resource() == &arena);
    BOOST_TEST(root.payload().get_allocator().resource() == &arena);
    BOOST_TEST(root.children()[0].first.get_allocator().resource() == &arena);
    BOOST_TEST(child.get_allocator().resource() == &arena);
    BOOST_TEST(child.payload().get_allocator().resource() == &arena);
    BOOST_TEST(child.children()[0].first.get_allocator().resource() == &arena);
    BOOST_TEST(grandchild.get_allocator().resource() == &arena);
    BOOST_TEST(grandchild.payload().get_allocator().resource() == &arena);
}

BOOST_AUTO_TEST_CASE(allocator_extended_copy_uses_given_resource) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_config_tree root(&arena);
    root.children().emplace_back(bq::test::long_text('k').c_str(),
                                 bq::test::long_text('v').c_str());

    pmr_config_tree copy(root, &other);
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.get_allocator().resource() == &other);
    BOOST_TEST(copy.children()[0].first.get_allocator().resource() == &other);
    BOOST_TEST(copy.children()[0].second.payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE(copy_assignment_keeps_destination_resource) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_config_tree source(&arena);
    source.children()
        .emplace_back(bq::test::long_text('k').c_str(), bq::test::long_text('v').c_str())
        .second.children()
        .emplace_back(bq::test::long_text('x').c_str(), bq::test::long_text('y').c_str());

    pmr_config_tree destination(&other);
    destination = source;
    BOOST_TEST((destination == source));
    BOOST_TEST(destination.get_allocator().resource() == &other);
    auto const& child = destination.children()[0];
    BOOST_TEST(child.first.get_allocator().resource() == &other);
    BOOST_TEST(child.second.payload().get_allocator().resource() == &other);
    auto const& grandchild = child.second.children()[0];
    BOOST_TEST(grandchild.first.get_allocator().resource() == &other);
    BOOST_TEST(grandchild.second.payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE(path_copy_assignment_keeps_destination_resource) {
    bq::test::counting_resource arena;
    bq::test::counting_resource other;
    pmr_config_tree source(bq::test::long_text('p').c_str(), &arena);
    source.children().emplace_back(bq::test::long_text('k').c_str(),
                                   bq::test::long_text('v').c_str());

    pmr_config_tree destination(&other);
    auto& replaced = destination[bq::single(bq::test::long_text('n').c_str())] = source;
    BOOST_TEST((replaced == source));
    BOOST_TEST(replaced.payload().get_allocator().resource() == &other);
    BOOST_TEST(replaced.children()[0].first.get_allocator().resource() == &other);
    BOOST_TEST(replaced.children()[0].second.payload().get_allocator().resource() == &other);
}

BOOST_AUTO_TEST_CASE(plain_copy_uses_default_resource) {
    bq::test::counting_resource arena;
    pmr_config_tree root(&arena);
    root.children().emplace_back("k", "v");

    auto copy = root;
    BOOST_TEST((copy == root));
    BOOST_TEST(copy.get_allocator().resource() == std::pmr::get_default_resource());
}

BOOST_AUTO_TEST_CASE(arena_is_released_when_tree_is_destroyed) {
    bq::test::counting_resource arena;
    {
        pmr_config_tree root(&arena);
        root.children()
            .emplace_back(bq::test::long_text('k').c_str(), bq::test::long_text('v').c_str())
            .second.children()
            .emplace_back(bq::test::long_text('x').c_str(), bq::test::long_text('y').c_str());
        BOOST_TEST(arena.live() > 0u);
    }
    BOOST_TEST(arena.live() == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
