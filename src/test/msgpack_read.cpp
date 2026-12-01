#include <bq/doc.hpp>
#include <bq/format/msgpack.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "msgpack_support.hpp"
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
using bq::test::msgpack::bytes;
using bq::test::msgpack::fails_at;
using bq::test::msgpack::reads_as;

using errc = bq::format::msgpack::read_errc;

} // namespace

BOOST_AUTO_TEST_SUITE(msgpack_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_str_is_the_payload_in_each_length_form, Tree, documents) {
    auto const abc = bq::make_tree<Tree>({{bq::self, "abc"}});
    BOOST_TEST(reads_as(bytes("a3 61 62 63"), abc));
    BOOST_TEST(reads_as(bytes("d9 03 61 62 63"), abc));
    BOOST_TEST(reads_as(bytes("da 00 03 61 62 63"), abc));
    BOOST_TEST(reads_as(bytes("db 00 00 00 03 61 62 63"), abc));
    BOOST_TEST(reads_as(bytes("a0"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(maps_and_arrays_in_each_length_form_are_entries, Tree, documents) {
    // {"a": "1", "b": ["x", "y"]}
    auto const expected = bq::make_tree<Tree>({
        {"a", "1"},
        {"b", {{bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
    });
    BOOST_TEST(reads_as(bytes("82 a1 61 a1 31 a1 62 92 a1 78 a1 79"), expected));
    BOOST_TEST(reads_as(bytes("de 00 02 a1 61 a1 31 a1 62 dc 00 02 a1 78 a1 79"), expected));
    BOOST_TEST(
        reads_as(bytes("df 00 00 00 02 a1 61 a1 31 a1 62 dd 00 00 00 02 a1 78 a1 79"), expected));
    BOOST_TEST(reads_as(bytes("83 a1 61 a0 a1 62 80 a1 63 90"),
                        bq::make_tree<Tree>({{"a"}, {"b"}, {"c"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integers_in_each_format_fold_to_decimal_text, Tree, documents) {
    auto const folds_to = [](std::string_view hex, std::string_view text) {
        return reads_as(bytes(hex), bq::make_tree<Tree>({{bq::self, text}}));
    };
    BOOST_TEST(folds_to("00", "0"));
    BOOST_TEST(folds_to("7f", "127"));
    BOOST_TEST(folds_to("ff", "-1"));
    BOOST_TEST(folds_to("e0", "-32"));
    BOOST_TEST(folds_to("cc ff", "255"));
    BOOST_TEST(folds_to("cd 01 00", "256"));
    BOOST_TEST(folds_to("ce ff ff ff ff", "4294967295"));
    BOOST_TEST(folds_to("cf ff ff ff ff ff ff ff ff", "18446744073709551615"));
    BOOST_TEST(folds_to("d0 05", "5"));
    BOOST_TEST(folds_to("d0 80", "-128"));
    BOOST_TEST(folds_to("d1 ff 7f", "-129"));
    BOOST_TEST(folds_to("d2 80 00 00 00", "-2147483648"));
    BOOST_TEST(folds_to("d3 80 00 00 00 00 00 00 00", "-9223372036854775808"));
    BOOST_TEST(folds_to("d3 7f ff ff ff ff ff ff ff", "9223372036854775807"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floats_fold_to_the_shortest_text_of_their_width, Tree, documents) {
    auto const folds_to = [](std::string_view hex, std::string_view text) {
        return reads_as(bytes(hex), bq::make_tree<Tree>({{bq::self, text}}));
    };
    BOOST_TEST(folds_to("cb 3f f0 00 00 00 00 00 00", "1"));
    BOOST_TEST(folds_to("ca 3d cc cc cd", "0.1"));
    BOOST_TEST(folds_to("cb 3f b9 99 99 99 99 99 9a", "0.1"));
    BOOST_TEST(folds_to("ca ff 80 00 00", "-inf"));
    BOOST_TEST(folds_to("cb 7f f8 00 00 00 00 00 00", "nan"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(booleans_fold_to_text_and_nil_to_empty, Tree, documents) {
    BOOST_TEST(reads_as(bytes("93 c2 c3 c0"), bq::make_tree<Tree>({
                                                  {bq::append(""sv), "false"},
                                                  {bq::append(""sv), "true"},
                                                  {bq::append(""sv)},
                                              })));
    BOOST_TEST(reads_as(bytes("c0"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bin_is_a_binary_payload_in_each_length_form, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({{bq::self, "\x00\xFF"sv}});
    BOOST_TEST(reads_as(bytes("c4 02 00 ff"), expected));
    BOOST_TEST(reads_as(bytes("c5 00 02 00 ff"), expected));
    BOOST_TEST(reads_as(bytes("c6 00 00 00 02 00 ff"), expected));
    BOOST_TEST(reads_as(bytes("c4 00"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ext_values_are_their_data_bytes_and_the_type_is_dropped, Tree,
                              documents) {
    auto const data_of = [](std::string_view hex, std::string_view data) {
        return reads_as(bytes(hex), bq::make_tree<Tree>({{bq::self, data}}));
    };
    BOOST_TEST(data_of("d4 01 ff", "\xFF"));
    BOOST_TEST(data_of("d5 01 00 01", "\x00\x01"sv));
    BOOST_TEST(data_of("d6 ff 00 00 00 01", "\x00\x00\x00\x01"sv));
    BOOST_TEST(data_of("d7 01 00 00 00 00 00 00 00 02", "\0\0\0\0\0\0\0\x02"sv));
    BOOST_TEST(data_of("d8 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 03",
                       "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\x03"sv));
    BOOST_TEST(data_of("c7 03 01 61 62 63", "abc"));
    BOOST_TEST(data_of("c8 00 03 01 61 62 63", "abc"));
    BOOST_TEST(data_of("c9 00 00 00 03 01 61 62 63", "abc"));
    BOOST_TEST(reads_as(bytes("c7 00 05"), Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(str_keeps_its_bytes_when_it_is_not_utf8, Tree, documents) {
    BOOST_TEST(reads_as(bytes("a2 ff fe"), bq::make_tree<Tree>({{bq::self, "\xFF\xFE"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(scalar_and_binary_keys_fold_and_str_keys_unescape, Tree, documents) {
    // {1: "a", -1: "b", true: "c", nil: "d", 1.5: "e", h'ff': "f", ext(1, h'ee'): "g", "$$x": "h"}
    BOOST_TEST(reads_as(bytes("88 01 a1 61 ff a1 62 c3 a1 63 c0 a1 64 cb 3f f8 00 00 00 00 00 00"
                              " a1 65 c4 01 ff a1 66 d4 01 ee a1 67 a3 24 24 78 a1 68"),
                        bq::make_tree<Tree>({
                            {"1", "a"},
                            {"-1", "b"},
                            {"true", "c"},
                            {"", "d"},
                            {"1.5", "e"},
                            {"\xFF", "f"},
                            {"\xEE", "g"},
                            {"$x", "h"},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(markers_fit_and_repeated_keys_read_in_input_order, Tree, documents) {
    // {"$": 1, "k": "v"}
    BOOST_TEST(reads_as(bytes("82 a1 24 01 a1 6b a1 76"),
                        bq::make_tree<Tree>({{bq::self, "1"}, {"k", "v"}})));
    // {"$key": "k", "$items": ["1", "2"]}
    BOOST_TEST(reads_as(bytes("82 a4 24 6b 65 79 a1 6b a6 24 69 74 65 6d 73 92 a1 31 a1 32"),
                        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
    // {"k": "1", "k": "2"}
    BOOST_TEST(reads_as(bytes("82 a1 6b a1 31 a1 6b a1 32"),
                        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
    // {"$b64": "/w"}
    BOOST_TEST(
        reads_as(bytes("81 a4 24 62 36 34 a2 2f 77"), bq::make_tree<Tree>({{bq::self, "\xFF"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_never_used_byte_is_a_syntax_error, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("c1"), errc::syntax, 0));
    BOOST_TEST(fails_at<Tree>(bytes("92 a0 c1"), errc::syntax, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(truncation_inside_a_head_a_string_or_a_container_is_an_unexpected_end,
                              Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("cd 01"), errc::unexpected_end, 2));
    BOOST_TEST(fails_at<Tree>(bytes("d4"), errc::unexpected_end, 1));
    BOOST_TEST(fails_at<Tree>(bytes("c7 02 01 00"), errc::unexpected_end, 4));
    BOOST_TEST(fails_at<Tree>(bytes("a3 61 62"), errc::unexpected_end, 3));
    BOOST_TEST(fails_at<Tree>(bytes("82 a1 61 a0 a1 62"), errc::unexpected_end, 6));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_length_beyond_the_input_fails_without_reading_on, Tree, documents) {
    // The input-size check, not the default `max_entries`, rejects the length.
    constexpr bq::format::msgpack::read_options no_entry_limit{.max_entries = 0};
    BOOST_TEST(fails_at<Tree>(bytes("db ff ff ff ff 61 61 61 61 61"), errc::unexpected_end, 10,
                              no_entry_limit));
    BOOST_TEST(fails_at<Tree>(bytes("c6 ff ff ff ff 61 61 61 61 61"), errc::unexpected_end, 10,
                              no_entry_limit));
    BOOST_TEST(fails_at<Tree>(bytes("dd ff ff ff ff a0 a0 a0 a0 a0"), errc::unexpected_end, 10,
                              no_entry_limit));
    BOOST_TEST(fails_at<Tree>(bytes("df ff ff ff ff a0 a0 a0 a0 a0"), errc::unexpected_end, 10,
                              no_entry_limit));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_after_the_item_are_trailing_data, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("a0 a0"), errc::trailing_data, 1));
    BOOST_TEST(fails_at<Tree>(bytes("91 a0 00"), errc::trailing_data, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_or_map_key_is_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(bytes("81 90 a0"), errc::unsupported_key, 1));
    BOOST_TEST(fails_at<Tree>(bytes("81 a1 61 81 80 a0"), errc::unsupported_key, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_counts_nested_containers, Tree, documents) {
    auto const nested = bytes("91 91 a0");
    BOOST_TEST(bq::test::msgpack::read<Tree>(nested, {.max_depth = 2}).has_value());
    BOOST_TEST(fails_at<Tree>(nested, errc::depth_limit, 1, {.max_depth = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_entry_limit_counts_the_root_and_each_entry, Tree, documents) {
    auto const array = bytes("92 a0 a0");
    BOOST_TEST(bq::test::msgpack::read<Tree>(array, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(array, errc::entry_limit, 0, {.max_entries = 2}));
    auto const map = bytes("82 a1 61 a0 a1 62 a0");
    BOOST_TEST(bq::test::msgpack::read<Tree>(map, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(map, errc::entry_limit, 0, {.max_entries = 2}));
}

BOOST_AUTO_TEST_CASE(a_huge_count_fails_with_entry_limit_before_any_entry) {
    BOOST_TEST(
        fails_at<bq::doc>(bytes("dd ff ff ff ff a0"), errc::entry_limit, 0, {.max_entries = 100}));
}

BOOST_AUTO_TEST_CASE(input_is_any_range_of_byte_elements) {
    auto const expected = bq::make_doc({{bq::append(""sv), "a"}, {bq::append(""sv), "0"}});
    auto const data = bytes("92 a1 61 00");
    auto const as_bytes = std::as_bytes(std::span(data));
    BOOST_TEST((bq::msgpack.read(data) == expected));
    BOOST_TEST((bq::msgpack.read(as_bytes) == expected));
    BOOST_TEST(
        (bq::msgpack.read(std::vector<unsigned char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::msgpack.read(std::vector<signed char>(data.begin(), data.end())) == expected));
    BOOST_TEST((bq::msgpack.read(bq::test::input_only(as_bytes)) == expected));
    BOOST_TEST((bq::msgpack.read(bq::test::input_only(std::string_view(data))) == expected));
    BOOST_TEST((bq::msgpack.read(data, bq::profile::native, {.max_entries = 3}) == expected));
}

BOOST_AUTO_TEST_CASE(a_bounded_array_is_read_whole_and_a_string_literal_has_trailing_data) {
    unsigned char const array[] = {0x92, 0xA1, 0x61, 0x00};
    BOOST_TEST((bq::msgpack.read(array) ==
                bq::make_doc({{bq::append(""sv), "a"}, {bq::append(""sv), "0"}})));
    auto const literal = bq::msgpack.read("\xA1\x61");
    BOOST_TEST_REQUIRE(!literal.has_value());
    BOOST_TEST((literal.error() == bq::format::msgpack::read_error{errc::trailing_data, 2}));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    std::string const key = "a key too long for the small string buffer";
    std::string const payload = "a payload too long for the inline buffer";
    auto const data = bytes("81 d9 2a") + key + bytes("91 d9 28") + payload;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    auto const result = bq::msgpack.read<bq::test::pmr_doc>(data, {}, allocator).value();
    BOOST_TEST((bq::msgpack.read<bq::test::pmr_doc>(data, allocator).value() == result));
    BOOST_TEST((bq::msgpack.read<bq::test::pmr_doc>(data, bq::profile::native, allocator).value() ==
                result));
    BOOST_TEST(
        (bq::msgpack.read<bq::test::pmr_doc>(data, bq::profile::native, {}, allocator).value() ==
         result));
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result.get_allocator().resource() == &arena);
    auto const& [read_key, list] = *result.children().begin();
    BOOST_TEST(read_key.get_allocator().resource() == &arena);
    BOOST_TEST(list.get_allocator().resource() == &arena);
    BOOST_TEST(
        (result == bq::make_tree<bq::test::pmr_doc>({
                       {std::string_view(key), {{bq::append(""sv), std::string_view(payload)}}},
                   })));
}

BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    auto const data = bytes("91 d9 28") + std::string(40, 'p');
    bq::test::switchable_resource failing;
    failing.failing = true;
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::msgpack.read<bq::test::pmr_doc>(data, {}, allocator),
                      std::bad_alloc);
}

// One case per group of kawanet/msgpack-test-suite
// (https://github.com/kawanet/msgpack-test-suite). MIT License.
BOOST_AUTO_TEST_CASE_TEMPLATE(msgpack_test_suite_cases_read, Tree, documents) {
    auto const each_reads_as = [](std::initializer_list<std::string_view> encodings,
                                  Tree const& expected) {
        bool all = true;
        for (auto const hex : encodings) {
            BOOST_TEST_INFO("input " << hex);
            all = reads_as(bytes(hex), expected) && all;
        }
        return all;
    };
    auto const leaf = [](std::string_view text) { return bq::make_tree<Tree>({{bq::self, text}}); };
    // 10.nil, 11.bool
    BOOST_TEST(each_reads_as({"c0"}, Tree()));
    BOOST_TEST(each_reads_as({"c3"}, leaf("true")));
    // 12.binary
    BOOST_TEST(each_reads_as({"c4 02 00 ff", "c5 00 02 00 ff", "c6 00 00 00 02 00 ff"},
                             leaf("\x00\xFF"sv)));
    // 20.number-positive
    BOOST_TEST(each_reads_as({"cc 80", "cd 00 80", "ce 00 00 00 80", "cf 00 00 00 00 00 00 00 80",
                              "d1 00 80", "d2 00 00 00 80", "d3 00 00 00 00 00 00 00 80"},
                             leaf("128")));
    // 21.number-negative
    BOOST_TEST(each_reads_as({"d0 80", "d1 ff 80", "d2 ff ff ff 80", "d3 ff ff ff ff ff ff ff 80"},
                             leaf("-128")));
    // 22.number-float
    BOOST_TEST(each_reads_as({"ca 3f 00 00 00", "cb 3f e0 00 00 00 00 00 00"}, leaf("0.5")));
    // 23.number-bignum (the float32 encoding folds to other text: spec skip list)
    BOOST_TEST(each_reads_as(
        {"cf 00 00 00 01 00 00 00 00", "d3 00 00 00 01 00 00 00 00", "cb 41 f0 00 00 00 00 00 00"},
        leaf("4294967296")));
    // 30.string-ascii
    BOOST_TEST(each_reads_as({"a1 61", "d9 01 61", "da 00 01 61", "db 00 00 00 01 61"}, leaf("a")));
    // 31.string-utf8
    BOOST_TEST(each_reads_as({"b2 d0 9a d0 b8 d1 80 d0 b8 d0 bb d0 bb d0 b8 d1 86 d0 b0",
                              "d9 12 d0 9a d0 b8 d1 80 d0 b8 d0 bb d0 bb d0 b8 d1 86 d0 b0"},
                             leaf("\xD0\x9A\xD0\xB8\xD1\x80\xD0\xB8\xD0\xBB\xD0\xBB\xD0\xB8\xD1\x86"
                                  "\xD0\xB0")));
    // 32.string-emoji
    BOOST_TEST(each_reads_as({"a4 f0 9f 8d ba", "d9 04 f0 9f 8d ba"}, leaf("\xF0\x9F\x8D\xBA")));
    // 40.array
    BOOST_TEST(each_reads_as({"91 a1 61", "dc 00 01 a1 61", "dd 00 00 00 01 a1 61"},
                             bq::make_tree<Tree>({{bq::append(""sv), "a"}})));
    // 41.map
    BOOST_TEST(each_reads_as({"81 a1 61 01", "de 00 01 a1 61 01", "df 00 00 00 01 a1 61 01"},
                             bq::make_tree<Tree>({{"a", "1"}})));
    // 42.nested
    BOOST_TEST(each_reads_as(
        {"81 a1 61 80", "de 00 01 a1 61 de 00 00", "df 00 00 00 01 a1 61 df 00 00 00 00"},
        bq::make_tree<Tree>({{"a"}})));
    // 50.timestamp
    BOOST_TEST(each_reads_as({"d6 ff 5a 4a f6 a5"}, leaf("\x5A\x4A\xF6\xA5")));
    // 60.ext
    BOOST_TEST(each_reads_as(
        {"c7 03 07 70 71 72", "c8 00 03 07 70 71 72", "c9 00 00 00 03 07 70 71 72"}, leaf("pqr")));
}

BOOST_AUTO_TEST_SUITE_END()
