#include <bq/doc.hpp>
#include <bq/format/cbor.hpp>
#include <bq/make_tree.hpp>

#include "cbor_support.hpp"
#include "format_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::cbor::bytes;
using bq::test::cbor::fails_at;
using bq::test::cbor::reads_as;

using errc = bq::format::cbor::read_errc;

struct malformed {
    std::string_view hex;
    errc expected;
    std::size_t offset;
};

} // namespace

BOOST_AUTO_TEST_SUITE(cbor_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_string_is_the_payload, Tree, documents) {
    BOOST_TEST(reads_as(bytes("63 61 62 63"), bq::make_tree<Tree>({{bq::self, "abc"}})));
    BOOST_TEST(reads_as(bytes("60"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(maps_are_entries_with_text_keys_and_arrays_entries_with_empty_keys,
                              Tree, documents) {
    // {"a": "1", "b": ["x", "y"]}
    BOOST_TEST(reads_as(bytes("a2 61 61 61 31 61 62 82 61 78 61 79"),
                        bq::make_tree<Tree>({
                            {"a", "1"},
                            {"b", {{bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_strings_maps_and_arrays_are_empty_entries, Tree, documents) {
    BOOST_TEST(reads_as(bytes("a3 61 61 60 61 62 a0 61 63 80"),
                        bq::make_tree<Tree>({{"a"}, {"b"}, {"c"}})));
    BOOST_TEST(reads_as(bytes("a0"), Tree()));
    BOOST_TEST(reads_as(bytes("80"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indefinite_strings_are_joined_and_indefinite_containers_read, Tree,
                              documents) {
    BOOST_TEST(
        reads_as(bytes("7f 62 61 62 60 61 63 ff"), bq::make_tree<Tree>({{bq::self, "abc"}})));
    BOOST_TEST(reads_as(bytes("7f ff"), Tree()));
    // {_ "a": [_ "x"], "b": ""}
    BOOST_TEST(reads_as(bytes("bf 61 61 9f 61 78 ff 61 62 60 ff"),
                        bq::make_tree<Tree>({{"a", {{bq::append(""sv), "x"}}}, {"b"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_strings_keep_their_bytes_when_they_are_not_utf8, Tree,
                              documents) {
    BOOST_TEST(reads_as(bytes("62 ff fe"), bq::make_tree<Tree>({{bq::self, "\xFF\xFE"}})));
    BOOST_TEST(reads_as(bytes("a1 61 ff 60"), bq::make_tree<Tree>({{"\xFF"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_map_keys_read_as_entries_in_input_order, Tree, documents) {
    BOOST_TEST(
        reads_as(bytes("a3 61 6b 61 31 61 6a 61 32 61 6b 61 33"), bq::make_tree<Tree>({
                                                                      {bq::append("k"sv), "1"},
                                                                      {"j", "2"},
                                                                      {bq::append("k"sv), "3"},
                                                                  })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(markers_that_fit_their_form_become_payloads_and_sequences, Tree,
                              documents) {
    // {"$": "p", "k": "v"}
    BOOST_TEST(reads_as(bytes("a2 61 24 61 70 61 6b 61 76"),
                        bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}})));
    // {"$key": "k", "$items": ["1", "2"]}
    BOOST_TEST(reads_as(bytes("a2 64 24 6b 65 79 61 6b 66 24 69 74 65 6d 73 82 61 31 61 32"),
                        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
    // {"$pairs": [{"a": "1"}, {"a": "2"}]}
    BOOST_TEST(reads_as(bytes("a1 66 24 70 61 69 72 73 82 a1 61 61 61 31 a1 61 61 61 32"),
                        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}})));
    // {"$$x": "1", "$": ["a"]}: the Key loses one $, and $ does not fit an array.
    BOOST_TEST(reads_as(bytes("a2 63 24 24 78 61 31 61 24 81 61 61"),
                        bq::make_tree<Tree>({{"$x", "1"}, {"$", {{bq::append(""sv), "a"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integers_fold_to_decimal_text, Tree, documents) {
    BOOST_TEST(reads_as(bytes("00"), bq::make_tree<Tree>({{bq::self, "0"}})));
    BOOST_TEST(reads_as(bytes("18 64"), bq::make_tree<Tree>({{bq::self, "100"}})));
    BOOST_TEST(reads_as(bytes("38 63"), bq::make_tree<Tree>({{bq::self, "-100"}})));
    BOOST_TEST(reads_as(bytes("1b ff ff ff ff ff ff ff ff"),
                        bq::make_tree<Tree>({{bq::self, "18446744073709551615"}})));
    BOOST_TEST(reads_as(bytes("3b ff ff ff ff ff ff ff ff"),
                        bq::make_tree<Tree>({{bq::self, "-18446744073709551616"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floats_fold_to_the_shortest_text_of_their_width, Tree, documents) {
    auto const folds_to = [](std::string_view hex, std::string_view text) {
        return reads_as(bytes(hex), bq::make_tree<Tree>({{bq::self, text}}));
    };
    BOOST_TEST(folds_to("fb 3f f0 00 00 00 00 00 00", "1"));
    BOOST_TEST(folds_to("fa 3d cc cc cd", "0.1"));
    BOOST_TEST(folds_to("fb 3f b9 99 99 99 99 99 9a", "0.1"));
    BOOST_TEST(folds_to("f9 3e 00", "1.5"));
    BOOST_TEST(folds_to("f9 80 00", "-0"));
    BOOST_TEST(folds_to("f9 7c 00", "inf"));
    BOOST_TEST(folds_to("fa ff 80 00 00", "-inf"));
    BOOST_TEST(folds_to("fb 7f f8 00 00 00 00 00 00", "nan"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(booleans_and_simple_values_fold_to_text_and_null_to_empty, Tree,
                              documents) {
    // [false, true, null, undefined, simple(16), simple(255)]
    BOOST_TEST(reads_as(bytes("86 f4 f5 f6 f7 f0 f8 ff"), bq::make_tree<Tree>({
                                                              {bq::append(""sv), "false"},
                                                              {bq::append(""sv), "true"},
                                                              {bq::append(""sv)},
                                                              {bq::append(""sv)},
                                                              {bq::append(""sv), "16"},
                                                              {bq::append(""sv), "255"},
                                                          })));
    BOOST_TEST(reads_as(bytes("f6"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(tags_are_dropped_and_bignums_are_their_magnitude_bytes, Tree,
                              documents) {
    // 1(1363896240), 55799(["a"]), 0("x")
    BOOST_TEST(
        reads_as(bytes("c1 1a 51 4b 67 b0"), bq::make_tree<Tree>({{bq::self, "1363896240"}})));
    BOOST_TEST(
        reads_as(bytes("d9 d9 f7 81 61 61"), bq::make_tree<Tree>({{bq::append(""sv), "a"}})));
    BOOST_TEST(reads_as(bytes("c0 c1 61 78"), bq::make_tree<Tree>({{bq::self, "x"}})));
    // 2(h'010000000000000000'), 3(h'010000000000000000')
    auto const magnitude = bq::make_tree<Tree>({{bq::self, "\x01\0\0\0\0\0\0\0\0"sv}});
    BOOST_TEST(reads_as(bytes("c2 49 01 00 00 00 00 00 00 00 00"), magnitude));
    BOOST_TEST(reads_as(bytes("c3 49 01 00 00 00 00 00 00 00 00"), magnitude));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(byte_strings_are_binary_payloads_and_keys, Tree, documents) {
    // {h'ff': h'0001', "a": h'', "b": (_ h'61', h'62')}
    BOOST_TEST(reads_as(bytes("a3 41 ff 42 00 01 61 61 40 61 62 5f 41 61 41 62 ff"),
                        bq::make_tree<Tree>({{"\xFF", "\x00\x01"sv}, {"a"}, {"b", "ab"}})));
    // {h'2478': "1"}: a byte-string Key is never unescaped.
    BOOST_TEST(reads_as(bytes("a1 42 24 78 61 31"), bq::make_tree<Tree>({{"$x", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(scalar_keys_fold_to_text_keys_and_key_tags_are_dropped, Tree,
                              documents) {
    // {1: 2, -1: 1.5, true: "t", null: "n", 1(3): "tagged", 1.0: "f"}
    BOOST_TEST(reads_as(bytes("a6 01 02 20 f9 3e 00 f5 61 74 f6 61 6e c1 03 66 74 61 67 67 65 64"
                              " fb 3f f0 00 00 00 00 00 00 61 66"),
                        bq::make_tree<Tree>({
                            {"1", "2"},
                            {"-1", "1.5"},
                            {"true", "t"},
                            {"", "n"},
                            {"3", "tagged"},
                            {bq::append("1"sv), "f"},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_folded_scalar_fits_the_payload_marker, Tree, documents) {
    // {"$": 1, "k": true}
    BOOST_TEST(reads_as(bytes("a2 61 24 01 61 6b f5"),
                        bq::make_tree<Tree>({{bq::self, "1"}, {"k", "true"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_json_spellings_of_binary_markers_fit, Tree, documents) {
    // {"$b64": "/w"}
    BOOST_TEST(
        reads_as(bytes("a1 64 24 62 36 34 62 2f 77"), bq::make_tree<Tree>({{bq::self, "\xFF"}})));
    // {"$b64:/w": "1"}
    BOOST_TEST(
        reads_as(bytes("a1 67 24 62 36 34 3a 2f 77 61 31"), bq::make_tree<Tree>({{"\xFF", "1"}})));
    // {"$b64": "!"}: not base64, so a Key.
    BOOST_TEST(reads_as(bytes("a1 64 24 62 36 34 61 21"), bq::make_tree<Tree>({{"$b64", "!"}})));
}

// Cases of each kind from RFC 8949 Appendix F.1, via cbor-wg/cbor-test-vectors
// (https://github.com/cbor-wg/cbor-test-vectors). BSD-2-Clause.
BOOST_AUTO_TEST_CASE_TEMPLATE(not_well_formed_input_fails_with_its_code_and_offset, Tree,
                              documents) {
    std::array const cases{
        // End of input in a head.
        malformed{"18", errc::unexpected_end, 1},
        malformed{"1b 01 02 03 04 05 06 07", errc::unexpected_end, 8},
        malformed{"9a 01 ff 00", errc::unexpected_end, 4},
        malformed{"f8", errc::unexpected_end, 1},
        // Definite-length strings with short data.
        malformed{"41", errc::unexpected_end, 1},
        malformed{"7a ff ff ff ff 00", errc::unexpected_end, 6},
        malformed{"7b 7f ff ff ff ff ff ff ff 01 02 03", errc::unexpected_end, 12},
        // Definite-length maps and arrays not closed with enough items.
        malformed{"81", errc::unexpected_end, 1},
        malformed{"a2 01 02", errc::unexpected_end, 3},
        // Tag number not followed by tag content.
        malformed{"c0", errc::unexpected_end, 1},
        // Indefinite-length strings, maps and arrays not closed by a break.
        malformed{"5f 41 00", errc::unexpected_end, 3},
        malformed{"9f 01 02", errc::unexpected_end, 3},
        malformed{"bf 01 02 01 02", errc::unexpected_end, 5},
        // Reserved additional information values.
        malformed{"1c", errc::syntax, 0},
        malformed{"5d", errc::syntax, 0},
        malformed{"81 be", errc::syntax, 1},
        malformed{"fe", errc::syntax, 0},
        // Reserved two-byte encodings of simple values.
        malformed{"f8 1f", errc::syntax, 0},
        // Indefinite-length string chunks of the wrong type or not definite.
        malformed{"5f 61 00 ff", errc::syntax, 1},
        malformed{"5f c0 00 ff", errc::syntax, 1},
        malformed{"7f 7f 61 00 ff ff", errc::syntax, 1},
        // Break outside an indefinite-length item, in a definite container, after a tag.
        malformed{"ff", errc::syntax, 0},
        malformed{"82 00 ff", errc::syntax, 2},
        malformed{"9f c0 ff", errc::syntax, 2},
        // Break in an indefinite-length map after a key.
        malformed{"bf 00 ff", errc::syntax, 2},
        // Major types 0, 1 and 6 with additional information 31.
        malformed{"1f", errc::syntax, 0},
        malformed{"3f", errc::syntax, 0},
        malformed{"df", errc::syntax, 0},
    };
    for (auto const& [hex, expected, offset] : cases) {
        BOOST_TEST_INFO("input " << hex);
        BOOST_TEST(fails_at<Tree>(bytes(hex), expected, offset));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(truncation_inside_a_head_a_string_or_a_container_is_an_unexpected_end,
                              Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("19 01"), errc::unexpected_end, 2));
    BOOST_TEST(fails_at<Tree>(bytes("63 61 62"), errc::unexpected_end, 3));
    BOOST_TEST(fails_at<Tree>(bytes("a2 61 61 60 61 62"), errc::unexpected_end, 6));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_length_beyond_the_input_fails_without_reading_on, Tree, documents) {
    // The input-size check, not the default `max_entries`, rejects the length.
    constexpr bq::format::cbor::read_options no_entry_limit{.max_entries = 0};
    BOOST_TEST(fails_at<Tree>(bytes("7b 00 00 00 01 00 00 00 00 61"), errc::unexpected_end, 10,
                              no_entry_limit));
    BOOST_TEST(fails_at<Tree>(bytes("9b 00 00 00 01 00 00 00 00 60"), errc::unexpected_end, 10,
                              no_entry_limit));
    BOOST_TEST(fails_at<Tree>(bytes("bb 00 00 00 01 00 00 00 00 60"), errc::unexpected_end, 10,
                              no_entry_limit));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(truncated_and_ill_formed_input_fails_by_input_kind, Tree, documents) {
    for (auto const hex : {"91 ff", "a1 ff"}) {
        BOOST_TEST_CONTEXT(hex) {
            auto const data = bytes(hex);
            auto const sized = bq::cbor.read<Tree>(data);
            auto const streamed =
                bq::cbor.read<Tree>(bq::test::input_only(std::as_bytes(std::span(data))));
            BOOST_TEST_REQUIRE(!sized.has_value());
            BOOST_TEST_REQUIRE(!streamed.has_value());
            BOOST_TEST((sized.error() == bq::format::cbor::read_error{errc::unexpected_end, 2}));
            BOOST_TEST((streamed.error() == bq::format::cbor::read_error{errc::syntax, 1}));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_after_the_item_are_trailing_data, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("60 60"), errc::trailing_data, 1));
    BOOST_TEST(fails_at<Tree>(bytes("81 60 00"), errc::trailing_data, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_or_map_key_is_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("a1 80 60"), errc::unsupported_key, 1));
    BOOST_TEST(fails_at<Tree>(bytes("a1 61 61 a1 c0 a0 60"), errc::unsupported_key, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_counts_nested_containers, Tree, documents) {
    auto const nested = bytes("81 81 60");
    BOOST_TEST(bq::test::cbor::read<Tree>(nested, {.max_depth = 2}).has_value());
    BOOST_TEST(fails_at<Tree>(nested, errc::depth_limit, 1, {.max_depth = 1}));
    BOOST_TEST(fails_at<Tree>(bytes("9f bf ff ff"), errc::depth_limit, 1, {.max_depth = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_entry_limit_counts_the_root_and_each_entry, Tree, documents) {
    auto const definite = bytes("82 60 60");
    BOOST_TEST(bq::test::cbor::read<Tree>(definite, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(definite, errc::entry_limit, 0, {.max_entries = 2}));
    auto const map = bytes("a2 61 61 60 61 62 60");
    BOOST_TEST(bq::test::cbor::read<Tree>(map, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(map, errc::entry_limit, 0, {.max_entries = 2}));
    auto const indefinite = bytes("9f 60 bf 61 61 60 ff ff");
    BOOST_TEST(bq::test::cbor::read<Tree>(indefinite, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>(indefinite, errc::entry_limit, 3, {.max_entries = 3}));
    BOOST_TEST(fails_at<Tree>(indefinite, errc::entry_limit, 2, {.max_entries = 2}));
}

BOOST_AUTO_TEST_CASE(a_huge_count_fails_with_entry_limit_before_any_entry) {
    BOOST_TEST(fails_at<bq::doc>(bytes("9b 00 00 00 01 00 00 00 00 60"), errc::entry_limit, 0,
                                 {.max_entries = 100}));
}

BOOST_AUTO_TEST_CASE(input_is_any_range_of_byte_elements) {
    auto const expected = bq::make_doc({{bq::append(""sv), "a"}, {bq::append(""sv), "0"}});
    auto const data = bytes("82 61 61 00");
    auto const as_bytes = std::as_bytes(std::span(data));
    BOOST_TEST((bq::cbor.read(data) == expected));
    BOOST_TEST((bq::cbor.read(std::string_view(data)) == expected));
    BOOST_TEST((bq::cbor.read(as_bytes) == expected));
    BOOST_TEST(
        (bq::cbor.read(std::vector<std::byte>(as_bytes.begin(), as_bytes.end())) == expected));
    BOOST_TEST((bq::cbor.read(std::vector<unsigned char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::cbor.read(std::vector<signed char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::cbor.read(bq::test::input_only(as_bytes)) == expected));
    BOOST_TEST((bq::cbor.read(bq::test::input_only(std::string_view(data))) == expected));
    BOOST_TEST((bq::cbor.read(data, bq::profile::native, {.max_entries = 3}) == expected));
}

BOOST_AUTO_TEST_CASE(a_bounded_array_is_read_whole_and_a_string_literal_has_trailing_data) {
    unsigned char const array[] = {0x82, 0x61, 0x61, 0x00};
    BOOST_TEST(
        (bq::cbor.read(array) == bq::make_doc({{bq::append(""sv), "a"}, {bq::append(""sv), "0"}})));
    auto const literal = bq::cbor.read("\x61\x61");
    BOOST_TEST_REQUIRE(!literal.has_value());
    BOOST_TEST((literal.error() == bq::format::cbor::read_error{errc::trailing_data, 2}));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    // {"a key too long for the small string buffer": ["a payload too long for the inline buffer"]}
    std::string const key = "a key too long for the small string buffer";
    std::string const payload = "a payload too long for the inline buffer";
    auto const data = bytes("a1 78 2a") + key + bytes("81 78 28") + payload;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::optional<bq::test::pmr_doc> result;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    result = bq::cbor.read<bq::test::pmr_doc>(data, {}, allocator).value();
    BOOST_TEST((bq::cbor.read<bq::test::pmr_doc>(data, allocator).value() == *result));
    BOOST_TEST((bq::cbor.read<bq::test::pmr_doc>(data, bq::profile::native, allocator).value() ==
                *result));
    BOOST_TEST(
        (bq::cbor.read<bq::test::pmr_doc>(data, bq::profile::native, {}, allocator).value() ==
         *result));
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [read_key, list] = *result->children().begin();
    BOOST_TEST(read_key.get_allocator().resource() == &arena);
    BOOST_TEST(list.get_allocator().resource() == &arena);
    BOOST_TEST(
        (*result == bq::make_tree<bq::test::pmr_doc>({
                        {std::string_view(key), {{bq::append(""sv), std::string_view(payload)}}},
                    })));
}

BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    auto const data = bytes("81 78 28") + std::string(40, 'p');
    bq::test::switchable_resource failing;
    failing.failing = true;
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::cbor.read<bq::test::pmr_doc>(data, {}, allocator), std::bad_alloc);
}

BOOST_AUTO_TEST_SUITE_END()
