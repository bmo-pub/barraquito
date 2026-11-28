#include <bq/doc.hpp>
#include <bq/format/bson/write.hpp>
#include <bq/make_tree.hpp>

#include "bson_support.hpp"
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
using bq::test::bson::round_trips;
using bq::test::bson::written_hex;

} // namespace

BOOST_AUTO_TEST_SUITE(bson_write)

// Spec "Native Profile: Root": the empty Document is the empty document (5 bytes).
BOOST_AUTO_TEST_CASE_TEMPLATE(the_empty_document_is_five_bytes, Tree, documents) {
    BOOST_TEST(written_hex(Tree()) == "05 00 00 00 00");
}

// Spec "Native Profile": a text Payload is a string element.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_member_is_a_string_element, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"a", "b"}})) ==
               "0e 00 00 00 02 61 00 02 00 00 00 62 00 00");
}

// Spec "Native Profile": the empty Payload is the empty string.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_entry_is_the_empty_string, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"e"}})) ==
               "0d 00 00 00 02 65 00 01 00 00 00 00 00");
}

// Spec "Writing: measure, then write": nested documents and arrays with exact size prefixes;
// arrays have the keys "0", "1", ...
BOOST_AUTO_TEST_CASE_TEMPLATE(nested_documents_and_arrays_have_exact_sizes, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"d", {{"x", "y"}}}, {"l", {{bq::append(""sv), "1"}, {bq::append(""sv), "2"}}}});
    BOOST_TEST(written_hex(tree) == "30 00 00 00"
                                    " 03 64 00 0e 00 00 00 02 78 00 02 00 00 00 79 00 00"
                                    " 04 6c 00 17 00 00 00 02 30 00 02 00 00 00 31 00"
                                    " 02 31 00 02 00 00 00 32 00 00"
                                    " 00");
}

// Spec "Native Profile: Root": a root with no Children and a Payload is {"$": p}.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_root_is_a_dollar_document, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "p"}})) ==
               "0e 00 00 00 02 24 00 02 00 00 00 70 00 00");
}

// Spec "Native Profile: Root": a rule 1 root with Children is {"$items": [...]}.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_root_is_an_items_document, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}});
    BOOST_TEST(written_hex(tree) == "24 00 00 00 04 24 69 74 65 6d 73 00 17 00 00 00"
                                    " 02 30 00 02 00 00 00 61 00 02 31 00 02 00 00 00 62 00"
                                    " 00 00");
}

// Spec "Native Profile": rule 2 with a Payload; `$` comes first.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_2_writes_the_payload_as_dollar_first, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "p"}, {"a", "b"}});
    BOOST_TEST(written_hex(tree) == "17 00 00 00 02 24 00 02 00 00 00 70 00"
                                    " 02 61 00 02 00 00 00 62 00 00");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"n", tree}})) ==
               "1f 00 00 00 03 6e 00 17 00 00 00 02 24 00 02 00 00 00 70 00"
               " 02 61 00 02 00 00 00 62 00 00 00");
}

// Spec "Native Profile": rule 3 is `$`, `$key`, `$items`.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_3_writes_key_and_items, Tree, documents) {
    auto const tree =
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}});
    BOOST_TEST(written_hex(tree) == "39 00 00 00 02 24 00 02 00 00 00 70 00"
                                    " 02 24 6b 65 79 00 02 00 00 00 6b 00"
                                    " 04 24 69 74 65 6d 73 00 17 00 00 00"
                                    " 02 30 00 02 00 00 00 31 00 02 31 00 02 00 00 00 32 00 00"
                                    " 00");
}

// Spec "Native Profile": rule 4 is `$pairs`, an array of one-element documents.
BOOST_AUTO_TEST_CASE_TEMPLATE(rule_4_writes_pairs, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}});
    BOOST_TEST(written_hex(tree) == "45 00 00 00 04 24 70 61 69 72 73 00 38 00 00 00"
                                    " 03 30 00 0e 00 00 00 02 61 00 02 00 00 00 31 00 00"
                                    " 03 31 00 0e 00 00 00 02 62 00 02 00 00 00 32 00 00"
                                    " 03 32 00 0e 00 00 00 02 61 00 02 00 00 00 33 00 00"
                                    " 00 00");
}

// Spec "Native Profile: Keys": a Key that starts with `$` gets one more `$`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_dollar_key_is_escaped, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"$x", "y"}})) ==
               "10 00 00 00 02 24 24 78 00 02 00 00 00 79 00 00");
}

// Spec "Native Profile: Payloads": a Payload that fails the text check is binary subtype 0.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_control_byte_payload_is_binary_subtype_0, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"a", "\x01"}})) ==
               "0e 00 00 00 05 61 00 01 00 00 00 00 01 00");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{bq::self, "\xFF"}})) ==
               "0e 00 00 00 05 24 00 01 00 00 00 00 ff 00");
}

// Spec "Native Profile: Payloads": up to 4096 bytes of text is a string, 4097 is binary.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_text_limit_is_4_kib, Tree, documents) {
    auto const longest = std::string(4096, 'a');
    auto const too_long = longest + 'a';
    auto const at_limit = bq::test::bson::write_bytes(bq::make_tree<Tree>({{"a", longest}}));
    auto const above = bq::test::bson::write_bytes(bq::make_tree<Tree>({{"a", too_long}}));
    BOOST_TEST_REQUIRE(at_limit.has_value());
    BOOST_TEST_REQUIRE(above.has_value());
    BOOST_TEST(bq::test::bson::hex(std::span(*at_limit).first(11)) ==
               "0d 10 00 00 02 61 00 01 10 00 00");
    BOOST_TEST(bq::test::bson::hex(std::span(*above).first(12)) ==
               "0e 10 00 00 05 61 00 01 10 00 00 00");
}

// Spec "Native Profile: Keys": a Key that fails the text check is `$b64:` + base64.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_is_a_b64_key, Tree, documents) {
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"\xFF", "v"}})) ==
               "14 00 00 00 02 24 62 36 34 3a 2f 77 00 02 00 00 00 76 00 00");
    BOOST_TEST(written_hex(bq::make_tree<Tree>({{"a\0b"sv, "v"}})) ==
               "16 00 00 00 02 24 62 36 34 3a 59 51 42 69 00 02 00 00 00 76 00 00");
}

// Spec "Native Profile": each root form and Children rule reads back unchanged.
BOOST_AUTO_TEST_CASE_TEMPLATE(root_forms_survive_a_round_trip, Tree, documents) {
    auto const trees = {
        Tree(),
        bq::make_tree<Tree>({{bq::self, "p"}}),
        bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}}),
        bq::make_tree<Tree>({{bq::self, "p"}, {"a", "b"}}),
        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}}),
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}}),
        bq::make_tree<Tree>(
            {{bq::self, "p"}, {bq::append("a"sv), "1"}, {bq::append("b"sv), "2"},
             {bq::append("a"sv), "3"}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree));
    }
}

// Spec "Native Profile": Native round trip of the text JSON test Documents (json_read.cpp).
BOOST_AUTO_TEST_CASE_TEMPLATE(text_documents_survive_a_native_round_trip, Tree, documents) {
    auto const longest_text = std::string(4096, 'a');
    auto const trees = {
        bq::make_tree<Tree>({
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
        }),
        bq::make_tree<Tree>({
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
            {"pairs",
             {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
            {"items", {{bq::self, "p"}, {bq::append("$k"sv), "1"}, {bq::append("$k"sv), "2"}}},
            {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
        }),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree));
    }
}

// Spec "Native Profile": Native round trip of the JSON test Documents with binary Payloads and
// Keys (ubjson_write.cpp), with the 4 KiB text limit.
BOOST_AUTO_TEST_CASE_TEMPLATE(binary_documents_survive_a_native_round_trip, Tree, documents) {
    auto const longest_text = std::string(4096, 'a');
    auto const long_text = longest_text + 'a';
    auto const trees = {
        bq::make_tree<Tree>({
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
            {"key", {{bq::self, "p"}, {bq::append("\x00"sv), "1"}, {bq::append("\x00"sv), "2"}}},
        }),
        bq::make_tree<Tree>({{bq::self, "\x00"sv}}),
        bq::make_tree<Tree>({{bq::self, std::string_view(long_text)}, {"a", "b"}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree));
    }
}

// Spec "Public API": writer output is an output range; its value type when it is a byte element.
BOOST_AUTO_TEST_CASE(output_elements_follow_the_output_range) {
    auto const tree = bq::make_doc({{"a", "b"}});
    auto const expected = bq::test::bson::bytes("0e 00 00 00 02 61 00 02 00 00 00 62 00 00");
    std::vector<unsigned char> sized(expected.size());
    auto const sized_end = bq::bson::write(tree, sized);
    BOOST_TEST_REQUIRE(sized_end.has_value());
    BOOST_TEST((*sized_end == sized.end()));
    BOOST_TEST((std::string(sized.begin(), sized.end()) == expected));

    std::vector<std::byte> byte_out;
    auto const byte_end = bq::bson::write(
        tree, std::ranges::subrange(std::back_inserter(byte_out), std::unreachable_sentinel),
        bq::format::native);
    BOOST_TEST_REQUIRE(byte_end.has_value());
    BOOST_TEST(bq::test::bson::hex(byte_out) ==
               bq::test::bson::hex(std::as_bytes(std::span(expected))));

    std::array<char, 20> chars{};
    auto const char_end = bq::bson::write(tree, chars, bq::format::native, {});
    BOOST_TEST_REQUIRE(char_end.has_value());
    BOOST_TEST(std::string_view(chars.begin(), *char_end) == expected);
}

// Spec "Public API": `sink_full` with offset into a fixed buffer.
BOOST_AUTO_TEST_CASE(a_full_output_fails_with_sink_full_at_its_offset) {
    auto const tree = bq::make_doc({{"a", "bcd"}});
    std::array<std::byte, 8> small{};
    BOOST_TEST((bq::bson::write(tree, small) ==
                std::unexpected(bq::bson::write_error{{bq::bson::write_errc::sink_full, 8}})));
    std::array<std::byte, 15> no_end{};
    BOOST_TEST((bq::bson::write(tree, no_end) ==
                std::unexpected(bq::bson::write_error{{bq::bson::write_errc::sink_full, 15}})));
    std::array<std::byte, 16> exact{};
    BOOST_TEST(bq::bson::write(tree, exact).has_value());
}

BOOST_AUTO_TEST_SUITE_END()
