#include <bq/doc.hpp>
#if BQ_FORMAT_BQD
#include <bq/format/bqd.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif
#if BQ_FORMAT_TOML
#include <bq/format/toml.hpp>
#endif

#include "arena_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <memory_resource>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

namespace {

static_assert(std::is_same_v<bq::pmr::doc::children_type::key_type, std::pmr::string>);
static_assert(std::is_same_v<bq::pmr::doc::children_type::hasher, bq::doc::children_type::hasher>);
static_assert(
    std::is_same_v<bq::pmr::doc::children_type::key_equal, bq::doc::children_type::key_equal>);
static_assert(std::is_same_v<bq::pmr::doc::payload_type, bq::pmr::flexarray<std::byte>>);

using namespace std::string_view_literals;

using bq::test::check_sample;
using bq::test::entry_key;
using bq::test::entry_text;
using bq::test::indexed_width;
using bq::test::sample;

template <auto const& Format>
std::string written(bq::doc const& tree) {
    std::stringbuf out;
    BOOST_TEST_REQUIRE(Format.write(tree, out).has_value());
    return std::move(out).str();
}

template <auto const& Format>
void check_static_read() {
    auto const input = written<Format>(sample());
    bq::test::arena arena;
    auto const tree = arena.reach(
        [&] {
            return Format.template read<bq::pmr::doc>(std::string_view(input), arena.allocator())
                .value();
        },
        bq::test::transient_heap::allowed);
    check_sample(tree, &arena.resource);
}

template <class Tree>
Tree with_repeated_keys(Tree root) {
    auto add = [](Tree& node, std::string_view key, std::string_view text) -> Tree& {
        auto& child = node.children().emplace_back(key).second;
        child.payload().assign_range(std::as_bytes(std::span(text)));
        return child;
    };
    auto& list = add(root, "list", "");
    add(list, "x", "first");
    add(add(list, "y", "middle"), "", "nested");
    add(list, "x", "second");
    add(list, "", "");
    return root;
}

} // namespace

BOOST_AUTO_TEST_SUITE(pmr_doc)

BOOST_AUTO_TEST_CASE(arena_reach_catches_heap_keys, *boost::unit_test::expected_failures(1)) {
    auto const key = entry_key(0);
    bq::test::arena arena;
    bq::test::heap_key_doc tree(arena.allocator());
    arena.reach([&] { tree.children().emplace_back(key); });
}

BOOST_AUTO_TEST_CASE(make_doc_builds_every_entry_in_the_arena) {
    std::vector<std::string> keys;
    std::vector<std::string> texts;
    for (std::size_t n = 0; n < indexed_width; ++n) {
        keys.push_back(entry_key(n));
        texts.push_back(entry_text(n));
    }
    bq::test::arena arena;
    auto k = [&](std::size_t n) { return std::string_view(keys[n]); };
    auto t = [&](std::size_t n) { return std::string_view(texts[n]); };
    auto const tree = arena.reach([&] {
        return bq::pmr::make_doc(
            arena.allocator(),
            {
                {k(0), {{k(0), t(0)}}},    {k(1), {{k(1), t(1)}}},    {k(2), {{k(2), t(2)}}},
                {k(3), {{k(3), t(3)}}},    {k(4), {{k(4), t(4)}}},    {k(5), {{k(5), t(5)}}},
                {k(6), {{k(6), t(6)}}},    {k(7), {{k(7), t(7)}}},    {k(8), {{k(8), t(8)}}},
                {k(9), {{k(9), t(9)}}},    {k(10), {{k(10), t(10)}}}, {k(11), {{k(11), t(11)}}},
                {k(12), {{k(12), t(12)}}}, {k(13), {{k(13), t(13)}}}, {k(14), {{k(14), t(14)}}},
                {k(15), {{k(15), t(15)}}}, {k(16), {{k(16), t(16)}}}, {k(17), {{k(17), t(17)}}},
                {k(18), {{k(18), t(18)}}}, {k(19), {{k(19), t(19)}}},
            });
    });
    check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(make_doc_accepts_a_resource_pointer) {
    std::pmr::monotonic_buffer_resource arena;
    auto const built = bq::pmr::make_doc(&arena, {{"name", "barraquito"}, {"port", 8080}});
    BOOST_TEST(built.get_allocator().resource() == &arena);
    BOOST_TEST(built.as<std::string>(bq::single("name"sv)) == "barraquito");
    BOOST_TEST(built.as<int>(bq::single("port"sv)) == 8080);
}

BOOST_AUTO_TEST_CASE(put_adds_entries_in_the_arena) {
    std::vector<std::string> keys;
    std::vector<std::string> texts;
    for (std::size_t n = 0; n < indexed_width; ++n) {
        keys.push_back(entry_key(n));
        texts.push_back(entry_text(n));
    }
    bq::test::arena arena;
    bq::pmr::doc tree(arena.allocator());
    arena.reach([&] {
        for (std::size_t n = 0; n < indexed_width; ++n) {
            tree.put(bq::single(std::string_view(keys[n])) / bq::single(std::string_view(keys[n])),
                     std::string_view(texts[n]));
        }
    });
    check_sample(tree, &arena.resource);
}

BOOST_AUTO_TEST_CASE(a_copy_with_the_arena_allocator_stays_in_the_arena) {
    std::pmr::monotonic_buffer_resource source_arena;
    auto const source = sample(&source_arena);
    bq::test::arena arena;
    auto const copy = arena.reach([&] { return bq::pmr::doc(source, arena.allocator()); });
    check_sample(copy, &arena.resource);
}

BOOST_AUTO_TEST_CASE(a_codec_write_into_an_arena_document_stays_in_the_arena) {
    bq::test::arena arena;
    auto tree = sample(arena.allocator());
    auto const key = entry_key(indexed_width);
    auto const value = std::tuple{entry_text(0), entry_text(1), entry_text(2)};
    arena.reach([&] { tree.put(bq::single(std::string_view(key)), value); });
    bq::test::check_resource(tree, &arena.resource);
    BOOST_TEST(tree.children().size() == indexed_width + 1);
    BOOST_TEST((tree.as<std::tuple<std::string, std::string, std::string>>(
                    bq::single(std::string_view(key))) == value));
}

BOOST_AUTO_TEST_CASE(a_doc_converts_into_the_arena_and_back_exactly) {
    auto const source = with_repeated_keys(sample());
    bq::test::arena arena;
    auto const converted = arena.reach([&] { return bq::pmr::doc(source, arena.allocator()); });
    bq::test::check_resource(converted, &arena.resource);
    std::pmr::monotonic_buffer_resource expected_arena;
    BOOST_TEST((converted == with_repeated_keys(sample(&expected_arena))));

    BOOST_TEST((bq::doc(converted) == source));
    BOOST_TEST((bq::doc(bq::pmr::doc(source)) == source));
    static_assert(!std::is_convertible_v<bq::doc const&, bq::pmr::doc>);
    static_assert(!std::is_convertible_v<bq::pmr::doc const&, bq::doc>);
}

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_json_read_allocates_only_from_the_arena) {
    check_static_read<bq::json>();
}
#endif

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(a_static_read_accepts_a_resource_pointer) {
    std::pmr::monotonic_buffer_resource arena;
    auto const tree = bq::json.read<bq::pmr::doc>(R"({"title":"Barraquito"})"sv, &arena).value();
    BOOST_TEST(tree.get_allocator().resource() == &arena);
    BOOST_TEST(tree.as<std::string>(bq::single("title"sv)) == "Barraquito");
}
#endif

#if BQ_FORMAT_BQD
BOOST_AUTO_TEST_CASE(a_bqd_read_allocates_only_from_the_arena) {
    check_static_read<bq::bqd>();
}
#endif

#if BQ_FORMAT_CBOR
BOOST_AUTO_TEST_CASE(a_cbor_read_allocates_only_from_the_arena) {
    check_static_read<bq::cbor>();
}
#endif

#if BQ_FORMAT_TOML
BOOST_AUTO_TEST_CASE(a_toml_read_allocates_only_from_the_arena) {
    check_static_read<bq::toml>();
}
#endif

#if BQ_FORMAT_MSGPACK
BOOST_AUTO_TEST_CASE(a_msgpack_read_allocates_only_from_the_arena) {
    check_static_read<bq::msgpack>();
}
#endif

BOOST_AUTO_TEST_SUITE_END()
