#include <bq/doc.hpp>
#include <bq/format/msgpack/read.hpp>
#include <bq/format/msgpack/write.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"
#include "msgpack_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::msgpack::written_hex;

template <class Tree>
bool round_trips(Tree const& tree) {
    auto const out = bq::test::msgpack::write_bytes(tree);
    BOOST_TEST_REQUIRE(out.has_value());
    auto const result = bq::msgpack::read<Tree>(*out);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails at " << result.error().offset << " in "
                                            << bq::test::msgpack::hex(*out));
        return false;
    }
    if (*result != tree) {
        BOOST_TEST_MESSAGE("read differs from " << bq::test::msgpack::hex(*out));
        return false;
    }
    return true;
}

} // namespace

BOOST_AUTO_TEST_SUITE(msgpack_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tree_without_children_is_a_str, Tree, documents) {
    BOOST_TEST(written_hex(Tree()) == "a0");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "abc"}})) == "a3 61 62 63");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_1_is_an_array, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append(""sv), "a"},
                   {bq::append(""sv), {{bq::append(""sv), "b"}}},
                   {bq::append(""sv)},
               })) == "93 a1 61 91 a1 62 a0");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_2_is_a_map_with_the_payload_first, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"a", "1"}, {"b", ""}})) ==
               "82 a1 61 a1 31 a1 62 a0");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})) ==
               "82 a1 24 a1 70 a1 61 a1 31");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_3_is_a_map_of_payload_key_and_items, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::self, "p"},
                   {bq::append("k"sv), "1"},
                   {bq::append("k"sv), "2"},
               })) == "83 a1 24 a1 70 a4 24 6b 65 79 a1 6b a6 24 69 74 65 6d 73 92 a1 31 a1 32");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::self, "p"},
                   {bq::append(""sv), "1"},
                   {bq::append(""sv), "2"},
               })) == "82 a1 24 a1 70 a6 24 69 74 65 6d 73 92 a1 31 a1 32");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_4_is_a_map_of_payload_and_pairs, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append("a"sv), "1"},
                   {"b", "2"},
                   {bq::append("a"sv), "3"},
               })) == "81 a6 24 70 61 69 72 73 93 81 a1 61 a1 31 81 a1 62 a1 32 81 a1 61 a1 33");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_starts_with_a_dollar_gets_one_more, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"$x", "1"}})) == "81 a3 24 24 78 a1 31");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(heads_use_the_shortest_length_form, Tree, documents) {
    auto const str_head = [](std::size_t size) {
        auto const hex = written_hex(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}}));
        return hex.substr(0, hex.find(" 61"));
    };
    BOOST_TEST(str_head(31) == "bf");
    BOOST_TEST(str_head(32) == "d9 20");
    BOOST_TEST(str_head(255) == "d9 ff");
    BOOST_TEST(str_head(256) == "da 01 00");
    auto const bin_head = [](std::size_t size) {
        auto const hex = written_hex(bq::make_tree<Tree>({{bq::self, std::string(size, '\x02')}}));
        return hex.substr(0, hex.find(" 02"));
    };
    BOOST_TEST(bin_head(1) == "c4 01");
    BOOST_TEST(bin_head(256) == "c5 01 00");
    auto const array_head = [](std::size_t count) {
        Tree tree;
        for (std::size_t i = 0; i < count; ++i) {
            tree.children().emplace_back(std::string_view(),
                                         bq::make_tree<Tree>({{bq::self, "a"}}));
        }
        auto const hex = written_hex(tree);
        return hex.substr(0, hex.find(" a1"));
    };
    BOOST_TEST(array_head(15) == "9f");
    BOOST_TEST(array_head(16) == "dc 00 10");
    BOOST_TEST(array_head(65536) == "dd 00 01 00 00");
    auto const map_head = [](std::size_t count) {
        Tree tree;
        for (std::size_t i = 0; i < count; ++i) {
            tree.children().emplace_back(std::to_string(1000000 + i), Tree());
        }
        auto const hex = written_hex(tree);
        return hex.substr(0, hex.find(" a7"));
    };
    BOOST_TEST(map_head(15) == "8f");
    BOOST_TEST(map_head(16) == "de 00 10");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_of_4096_bytes_is_str_and_of_4097_bytes_is_bin, Tree,
                              documents) {
    auto const head_of = [](std::size_t size) {
        auto const hex = written_hex(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}}));
        return hex.substr(0, 8);
    };
    BOOST_TEST(head_of(4096) == "da 10 00");
    BOOST_TEST(head_of(4097) == "c5 10 01");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(payloads_that_fail_the_text_check_are_bin, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "a\x01"}})) == "c4 02 61 01");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "\x00\xFF"sv}})) == "c4 02 00 ff");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "a\tb"}})) == "a3 61 09 62");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_fail_the_text_check_are_bin_without_escape, Tree,
                              documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"\xFF", "\xFE"}, {"$\x01", "1"}})) ==
               "82 c4 01 ff c4 01 fe c4 02 24 01 a1 31");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append("\xFF"sv), "1"},
                   {bq::append("\xFF"sv), "2"},
               })) == "82 a4 24 6b 65 79 c4 01 ff a6 24 69 74 65 6d 73 92 a1 31 a1 32");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_payloads_and_keys_survive_a_round_trip, Tree, documents) {
    auto const longest_text = std::string(4096, 'a');
    auto const long_text = longest_text + 'a';
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"leaf", "\x00\x01\xFF"sv},
        {"longest", std::string_view(longest_text)},
        {"long", std::string_view(long_text)},
        {"controls", "a\x01\x7F"},
        {"del", "\x7F"},
        {"c1", "a\xC2\x85"},
        {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
        {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
        {std::string_view(long_text), "v"},
        {bq::append("\x01"sv)},
        {bq::append("\x01"sv), {{bq::self, "p"}, {"$env", "e"}}},
        {"$env", {{"$key", "k"}, {"$tree", "t"}}},
        {"$b64:AQ", "named like a binary key"},
        {"same", {{bq::append("\xFE"sv), "1"}, {bq::append("\xFE"sv), {{bq::self, "\xFF"}}}}},
        {"$b64", "/w"},
        {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
    })));
    BOOST_TEST(round_trips(bq::make_tree<Tree>({{bq::self, "\x00"sv}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_only_documents_survive_a_round_trip, Tree, documents) {
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {bq::append("item"sv), "true"},
        {bq::append("item"sv), "null"},
        {bq::append(""sv), "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9"},
        {"empty"},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    })));
    auto const longest_text = std::string(4096, 'a');
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {"text", "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9 \xE2\x80\xA8 \xEF\xBB\xBF"},
        {"empty"},
        {"", "empty key"},
        {"longest", std::string_view(longest_text)},
        {std::string(1100, 'k'), "long key"},
        {"pairs", {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
        {"items", {{bq::self, "p"}, {bq::append("$k"sv), "1"}, {bq::append("$k"sv), "2"}}},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    })));
    BOOST_TEST(round_trips(bq::make_tree<Tree>({{bq::self, "p"}})));
    BOOST_TEST(round_trips(Tree()));
}

BOOST_AUTO_TEST_CASE(output_elements_follow_the_output_range) {
    auto const tree = bq::make_doc({{"a", "b"}});
    std::vector<unsigned char> sized(5);
    auto const sized_end = bq::msgpack::write(tree, sized);
    BOOST_TEST_REQUIRE(sized_end.has_value());
    BOOST_TEST((*sized_end == sized.end()));
    BOOST_TEST((sized == std::vector<unsigned char>{0x81, 0xA1, 0x61, 0xA1, 0x62}));

    std::vector<std::byte> byte_out;
    auto const byte_end = bq::msgpack::write(
        tree, std::ranges::subrange(std::back_inserter(byte_out), std::unreachable_sentinel),
        bq::format::native);
    BOOST_TEST_REQUIRE(byte_end.has_value());
    BOOST_TEST(bq::test::msgpack::hex(byte_out) == "81 a1 61 a1 62");

    std::array<char, 8> chars{};
    auto const char_end = bq::msgpack::write(tree, chars);
    BOOST_TEST_REQUIRE(char_end.has_value());
    BOOST_TEST(std::string_view(chars.begin(), *char_end) == "\x81\xA1\x61\xA1\x62"sv);
}

BOOST_AUTO_TEST_CASE(a_full_output_fails_with_sink_full_at_its_offset) {
    auto const tree = bq::make_doc({{"a", "bcd"}});
    std::array<std::byte, 4> small{};
    BOOST_TEST((bq::msgpack::write(tree, small) == std::unexpected(bq::msgpack::write_error{
                                                       {bq::msgpack::write_errc::sink_full, 4}})));
    std::array<std::byte, 2> tiny{};
    BOOST_TEST((bq::msgpack::write(tree, tiny) == std::unexpected(bq::msgpack::write_error{
                                                      {bq::msgpack::write_errc::sink_full, 2}})));
}

BOOST_AUTO_TEST_CASE(the_interop_profile_reads_and_writes_text_documents) {
    auto const tree = bq::make_doc({{"a", "b"}, {"c", "d"}});
    std::vector<std::byte> out;
    BOOST_TEST_REQUIRE(bq::msgpack::write(tree,
                                          std::ranges::subrange(std::back_inserter(out),
                                                                std::unreachable_sentinel),
                                          bq::format::interop)
                           .has_value());
    BOOST_TEST(bq::test::msgpack::hex(out) == "82 a1 61 a1 62 a1 63 a1 64");
    BOOST_TEST((bq::msgpack::read(out, bq::format::interop) == tree));
}

BOOST_AUTO_TEST_SUITE_END()
