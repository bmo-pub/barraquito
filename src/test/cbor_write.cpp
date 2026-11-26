#include <bq/doc.hpp>
#include <bq/format/cbor/read.hpp>
#include <bq/format/cbor/write.hpp>
#include <bq/make_tree.hpp>

#include "cbor_support.hpp"
#include "json_support.hpp"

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
using bq::test::cbor::written_hex;

template <class Tree>
bool round_trips(Tree const& tree) {
    auto const out = bq::test::cbor::write_bytes(tree);
    BOOST_TEST_REQUIRE(out.has_value());
    auto const result = bq::cbor::read<Tree>(*out);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails at " << result.error().offset << " in "
                                            << bq::test::cbor::hex(*out));
        return false;
    }
    if (*result != tree) {
        BOOST_TEST_MESSAGE("read differs from " << bq::test::cbor::hex(*out));
        return false;
    }
    return true;
}

} // namespace

BOOST_AUTO_TEST_SUITE(cbor_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tree_without_children_is_a_text_string, Tree, documents) {
    BOOST_TEST(written_hex(Tree()) == "60");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "abc"}})) == "63 61 62 63");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_1_is_an_array, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append(""sv), "a"},
                   {bq::append(""sv), {{bq::append(""sv), "b"}}},
                   {bq::append(""sv)},
               })) == "83 61 61 81 61 62 60");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_2_is_a_map_with_the_payload_first, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"a", "1"}, {"b", ""}})) ==
               "a2 61 61 61 31 61 62 60");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})) ==
               "a2 61 24 61 70 61 61 61 31");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_3_is_a_map_of_payload_key_and_items, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::self, "p"},
                   {bq::append("k"sv), "1"},
                   {bq::append("k"sv), "2"},
               })) == "a3 61 24 61 70 64 24 6b 65 79 61 6b 66 24 69 74 65 6d 73 82 61 31 61 32");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::self, "p"},
                   {bq::append(""sv), "1"},
                   {bq::append(""sv), "2"},
               })) == "a2 61 24 61 70 66 24 69 74 65 6d 73 82 61 31 61 32");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(rule_4_is_a_map_of_payload_and_pairs, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append("a"sv), "1"},
                   {"b", "2"},
                   {bq::append("a"sv), "3"},
               })) == "a1 66 24 70 61 69 72 73 83 a1 61 61 61 31 a1 61 62 61 32 a1 61 61 61 33");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_starts_with_a_dollar_gets_one_more, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"$x", "1"}})) == "a1 63 24 24 78 61 31");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(heads_use_the_shortest_argument, Tree, documents) {
    auto const head_of = [](std::size_t size) {
        auto const hex = written_hex(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}}));
        return hex.substr(0, hex.find(" 61"));
    };
    BOOST_TEST(head_of(23) == "77");
    BOOST_TEST(head_of(24) == "78 18");
    BOOST_TEST(head_of(255) == "78 ff");
    BOOST_TEST(head_of(256) == "79 01 00");
    BOOST_TEST(head_of(4096) == "79 10 00");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_of_4096_bytes_is_text_and_of_4097_bytes_is_binary, Tree,
                              documents) {
    auto const head_of = [](std::size_t size) {
        auto const hex = written_hex(bq::make_tree<Tree>({{bq::self, std::string(size, 'a')}}));
        return hex.substr(0, 8);
    };
    BOOST_TEST(head_of(4096) == "79 10 00");
    BOOST_TEST(head_of(4097) == "59 10 01");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(payloads_that_fail_the_text_check_are_byte_strings, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "a\x01"}})) == "42 61 01");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "\x00\xFF"sv}})) == "42 00 ff");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "\x7F"}})) == "41 7f");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "a\tb"}})) == "63 61 09 62");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_fail_the_text_check_are_byte_strings_without_escape, Tree,
                              documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"\xFF", "\xFE"}, {"$\x01", "1"}})) ==
               "a2 41 ff 41 fe 42 24 01 61 31");
    // $key's value follows the Key rule.
    BOOST_TEST(written_hex(bq::make_tree<Tree>({
                   {bq::append("\xFF"sv), "1"},
                   {bq::append("\xFF"sv), "2"},
               })) == "a2 64 24 6b 65 79 41 ff 66 24 69 74 65 6d 73 82 61 31 61 32");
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
    auto const sized_end = bq::cbor::write(tree, sized);
    BOOST_TEST_REQUIRE(sized_end.has_value());
    BOOST_TEST((*sized_end == sized.end()));
    BOOST_TEST((sized == std::vector<unsigned char>{0xA1, 0x61, 0x61, 0x61, 0x62}));

    std::vector<std::byte> byte_out;
    auto const byte_end = bq::cbor::write(
        tree, std::ranges::subrange(std::back_inserter(byte_out), std::unreachable_sentinel),
        bq::format::native);
    BOOST_TEST_REQUIRE(byte_end.has_value());
    BOOST_TEST(bq::test::cbor::hex(byte_out) == "a1 61 61 61 62");

    std::array<char, 8> chars{};
    auto const char_end = bq::cbor::write(tree, chars);
    BOOST_TEST_REQUIRE(char_end.has_value());
    BOOST_TEST(std::string_view(chars.begin(), *char_end) == "\xA1\x61\x61\x61\x62"sv);
}

BOOST_AUTO_TEST_CASE(a_full_output_fails_with_sink_full_at_its_offset) {
    auto const tree = bq::make_doc({{"a", "bcd"}});
    std::array<std::byte, 4> small{};
    BOOST_TEST((bq::cbor::write(tree, small) ==
                std::unexpected(bq::cbor::write_error{{bq::cbor::write_errc::sink_full, 4}})));
    std::array<std::byte, 2> tiny{};
    BOOST_TEST((bq::cbor::write(tree, tiny) ==
                std::unexpected(bq::cbor::write_error{{bq::cbor::write_errc::sink_full, 2}})));
}

BOOST_AUTO_TEST_SUITE_END()
