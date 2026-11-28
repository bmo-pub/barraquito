#include <bq/doc.hpp>
#include <bq/format/bson/read.hpp>
#include <bq/make_tree.hpp>

#include "bson_support.hpp"
#include "json_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <initializer_list>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::bson::bytes;
using bq::test::bson::document;
using bq::test::bson::fails_at;
using bq::test::bson::reads_as;

using errc = bq::bson::read_errc;

struct malformed {
    std::string_view rule;
    std::string input;
    errc expected;
    std::size_t offset;
};

void check_failures(std::initializer_list<malformed> cases) {
    for (auto const& [rule, input, expected, offset] : cases) {
        BOOST_TEST_INFO("rule: " << rule);
        BOOST_TEST(fails_at<bq::doc>(input, expected, offset));
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(bson_read)

// Spec "Wire format": element = type, key cstring, value; string = int32 size, bytes, 0x00.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_element_is_a_member, Tree, documents) {
    BOOST_TEST(reads_as(bytes("0e 00 00 00 02 61 00 02 00 00 00 62 00 00"),
                        bq::make_tree<Tree>({{"a", "b"}})));
}

// Spec "Wire format": the empty document is 5 bytes.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_empty_document_is_the_empty_tree, Tree, documents) {
    BOOST_TEST(reads_as(bytes("05 00 00 00 00"), Tree()));
}

// Spec "Wire format": embedded documents (0x03) and arrays (0x04).
BOOST_AUTO_TEST_CASE_TEMPLATE(documents_are_mappings_and_arrays_are_sequences, Tree, documents) {
    auto const data = bytes("30 00 00 00"
                            " 03 64 00 0e 00 00 00 02 78 00 02 00 00 00 79 00 00"
                            " 04 6c 00 17 00 00 00 02 30 00 02 00 00 00 31 00"
                            " 02 31 00 02 00 00 00 32 00 00"
                            " 00");
    BOOST_TEST(reads_as(
        data, bq::make_tree<Tree>({{"d", {{"x", "y"}}},
                                   {"l", {{bq::append(""sv), "1"}, {bq::append(""sv), "2"}}}})));
}

// Spec "Reading": array element keys are ignored; any key is accepted.
BOOST_AUTO_TEST_CASE_TEMPLATE(array_keys_are_dropped, Tree, documents) {
    auto const data = document("04 6c 00 17 00 00 00 02 35 00 02 00 00 00 31 00"
                               " 02 78 00 02 00 00 00 32 00 00");
    BOOST_TEST(reads_as(data, bq::make_tree<Tree>({{"l",
                                                    {{bq::append(""sv), "1"},
                                                     {bq::append(""sv), "2"}}}})));
}

// Spec "Reading": repeated keys read as Entries in input order.
BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_keys_read_in_order, Tree, documents) {
    auto const data = document("02 61 00 02 00 00 00 31 00 02 62 00 02 00 00 00 32 00"
                               " 02 61 00 02 00 00 00 33 00");
    BOOST_TEST(reads_as(data, bq::make_tree<Tree>({{bq::append("a"sv), "1"},
                                                   {bq::append("b"sv), "2"},
                                                   {bq::append("a"sv), "3"}})));
}

// Spec "Reading": `0x00` is valid inside strings.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_zero_byte_inside_a_string_reads, Tree, documents) {
    BOOST_TEST(reads_as(document("02 61 00 04 00 00 00 78 00 79 00"),
                        bq::make_tree<Tree>({{"a", "x\0y"sv}})));
}

// Spec "Native Profile": the Markers fit (ADR 0012).
BOOST_AUTO_TEST_CASE_TEMPLATE(markers_fit_on_read, Tree, documents) {
    BOOST_TEST(reads_as(document("02 24 00 02 00 00 00 70 00"),
                        bq::make_tree<Tree>({{bq::self, "p"}})));
    BOOST_TEST(reads_as(document("04 24 69 74 65 6d 73 00 17 00 00 00"
                                 " 02 30 00 02 00 00 00 61 00 02 31 00 02 00 00 00 62 00 00"),
                        bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}})));
    BOOST_TEST(reads_as(document("02 24 24 78 00 02 00 00 00 79 00"),
                        bq::make_tree<Tree>({{"$x", "y"}})));
}

// Spec "Wire format": every element type reads, also those that fold (work item 03).
BOOST_AUTO_TEST_CASE(every_element_type_reads) {
    auto const data = document("01 64 00 00 00 00 00 00 00 f0 3f"     // double
                               " 02 73 00 02 00 00 00 61 00"          // string
                               " 03 6f 00 05 00 00 00 00"             // document
                               " 04 6c 00 05 00 00 00 00"             // array
                               " 05 62 00 01 00 00 00 00 ff"          // binary
                               " 05 32 00 05 00 00 00 02 01 00 00 00 ff" // old binary
                               " 06 75 00"                            // undefined
                               " 07 69 00 00 01 02 03 04 05 06 07 08 09 0a 0b" // ObjectId
                               " 08 74 00 01"                         // bool
                               " 09 44 00 00 00 00 00 00 00 00 00"    // UTC datetime
                               " 0a 6e 00"                            // null
                               " 0b 72 00 61 00 69 00"                // regex
                               " 0c 70 00 02 00 00 00 63 00 00 01 02 03 04 05 06 07 08 09 0a 0b"
                               " 0d 6a 00 02 00 00 00 78 00"          // JavaScript code
                               " 0e 79 00 02 00 00 00 73 00"          // symbol
                               " 0f 77 00 0f 00 00 00 02 00 00 00 63 00 05 00 00 00 00"
                               " 10 4e 00 01 00 00 00"                // int32
                               " 11 54 00 01 00 00 00 02 00 00 00"    // timestamp
                               " 12 4c 00 01 00 00 00 00 00 00 00"    // int64
                               " 13 4d 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 40 30"
                               " ff 6d 00"                            // min key
                               " 7f 58 00");                          // max key
    auto const result = bq::test::bson::read<bq::doc>(data);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 22u);
}

// Spec "Native Profile: Folding": every scalar reads as its Interop Payload text.
BOOST_AUTO_TEST_CASE_TEMPLATE(scalars_fold_to_their_interop_text, Tree, documents) {
    auto const data = document("01 64 00 9a 99 99 99 99 99 b9 3f"                  // double 0.1
                               " 01 69 00 00 00 00 00 00 00 f0 7f"                 // inf
                               " 01 6a 00 00 00 00 00 00 00 f0 ff"                 // -inf
                               " 01 6e 00 01 00 00 00 00 00 f8 7f"                 // NaN
                               " 10 4e 00 ff ff ff ff"                             // int32 -1
                               " 12 4c 00 00 00 00 00 00 00 00 80"                 // int64 min
                               " 08 74 00 01 08 66 00 00"                          // bool
                               " 09 44 00 00 e4 0b 54 02 00 00 00"                 // date
                               " 07 4f 00 00 01 02 03 04 05 06 07 08 09 0a fb"     // ObjectId
                               " 13 4d 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 40 30"
                               " 0d 4a 00 02 00 00 00 78 00"                       // JavaScript
                               " 0e 73 00 02 00 00 00 79 00");                     // symbol
    BOOST_TEST(reads_as(data, bq::make_tree<Tree>({
                                  {"d", "0.1"},
                                  {"i", "inf"},
                                  {"j", "-inf"},
                                  {"n", "nan"},
                                  {"N", "-1"},
                                  {"L", "-9223372036854775808"},
                                  {"t", "true"},
                                  {"f", "false"},
                                  {"D", "10000000000"},
                                  {"O", "000102030405060708090afb"},
                                  {"M", "01000000000000000000000000004030"},
                                  {"J", "x"},
                                  {"s", "y"},
                              })));
}

// Spec "Native Profile: Empty": the types without a Native value read as empty Entries.
BOOST_AUTO_TEST_CASE_TEMPLATE(valueless_types_read_as_empty_entries, Tree, documents) {
    auto const data =
        document("06 75 00 0a 6e 00 ff 6d 00 7f 58 00"
                 " 0c 70 00 02 00 00 00 63 00 00 01 02 03 04 05 06 07 08 09 0a 0b"
                 " 0f 77 00 0f 00 00 00 02 00 00 00 63 00 05 00 00 00 00"
                 " 02 73 00 01 00 00 00 00 03 6f 00 05 00 00 00 00 04 6c 00 05 00 00 00 00");
    BOOST_TEST(reads_as(data, bq::make_tree<Tree>({{"u"}, {"n"}, {"m"}, {"X"}, {"p"}, {"w"},
                                                   {"s"}, {"o"}, {"l"}})));
}

// Spec "Native Profile: Structural types": timestamp and regex read as plain mappings.
BOOST_AUTO_TEST_CASE_TEMPLATE(timestamp_and_regex_read_as_mappings, Tree, documents) {
    auto const data = document("11 54 00 01 00 00 00 02 00 00 00"   // increment 1, time 2
                               " 0b 72 00 61 2b 00 78 69 00");      // /a+/xi
    auto const expected = bq::make_tree<Tree>({
        {"T", {{"time", "2"}, {"increment", "1"}}},
        {"r", {{"pattern", "a+"}, {"options", "xi"}}},
    });
    BOOST_TEST(reads_as(data, expected));
    auto const written =
        document("03 54 00 22 00 00 00 02 74 69 6d 65 00 02 00 00 00 32 00"
                 " 02 69 6e 63 72 65 6d 65 6e 74 00 02 00 00 00 31 00 00"
                 " 03 72 00 25 00 00 00 02 70 61 74 74 65 72 6e 00 03 00 00 00 61 2b 00"
                 " 02 6f 70 74 69 6f 6e 73 00 03 00 00 00 78 69 00 00");
    BOOST_TEST(bq::test::bson::written_hex(expected) ==
               bq::test::bson::hex(std::as_bytes(std::span(written))));
}

// Spec "Reading: limits": a timestamp or regex counts itself and its two children.
BOOST_AUTO_TEST_CASE_TEMPLATE(timestamp_and_regex_count_three_entries, Tree, documents) {
    auto const timestamp = document("11 54 00 01 00 00 00 02 00 00 00");
    BOOST_TEST(bq::test::bson::read<Tree>(timestamp, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>(timestamp, errc::entry_limit, 4, {.max_entries = 3}));
    auto const regex = document("0b 72 00 61 00 00");
    BOOST_TEST(bq::test::bson::read<Tree>(regex, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>(regex, errc::entry_limit, 4, {.max_entries = 3}));
}

// Spec "Native Profile: Binary": any subtype is a binary Payload; the subtype is dropped.
BOOST_AUTO_TEST_CASE_TEMPLATE(binary_subtypes_are_dropped, Tree, documents) {
    auto const data = document("05 30 00 01 00 00 00 00 ff"
                               " 05 34 00 02 00 00 00 04 01 02"
                               " 05 38 00 01 00 00 00 80 00"
                               " 05 32 00 05 00 00 00 02 01 00 00 00 7f"
                               " 05 65 00 00 00 00 00 03");
    BOOST_TEST(reads_as(data, bq::make_tree<Tree>({{"0", "\xFF"},
                                                   {"4", "\x01\x02"},
                                                   {"8", "\x00"sv},
                                                   {"2", "\x7F"},
                                                   {"e"}})));
}

// Spec "Native Profile": a binary `$` is a binary Payload (ADR 0012).
BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_dollar_is_the_payload, Tree, documents) {
    BOOST_TEST(reads_as(document("05 24 00 01 00 00 00 00 ff"),
                        bq::make_tree<Tree>({{bq::self, "\xFF"}})));
}

// Spec "Native Profile: Keys": a `$b64:` key is a binary Key.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_key_is_a_binary_key, Tree, documents) {
    BOOST_TEST(reads_as(document("02 24 62 36 34 3a 2f 77 00 02 00 00 00 76 00"),
                        bq::make_tree<Tree>({{"\xFF", "v"}})));
    BOOST_TEST(reads_as(document("02 24 62 36 34 3a 59 51 42 69 00 02 00 00 00 76 00"),
                        bq::make_tree<Tree>({{"a\0b"sv, "v"}})));
}

// Spec "Native Profile: Markers": the JSON spelling {"$b64": "..."} fits as a binary Payload.
BOOST_AUTO_TEST_CASE_TEMPLATE(b64_text_fits_as_a_binary_payload, Tree, documents) {
    BOOST_TEST(reads_as(document("03 61 00 12 00 00 00 02 24 62 36 34 00 03 00 00 00 2f 77 00 00"),
                        bq::make_tree<Tree>({{"a", "\xFF"}})));
    BOOST_TEST(reads_as(document("02 24 62 36 34 00 03 00 00 00 2f 77 00"),
                        bq::make_tree<Tree>({{bq::self, "\xFF"}})));
}

// Spec "Reading: well-formedness": each `syntax` rule, at the offset of the offending part.
BOOST_AUTO_TEST_CASE(each_syntax_rule_fails_at_its_offset) {
    check_failures({
        {"document size below 5", bytes("04 00 00 00 00"), errc::syntax, 0},
        {"nested document size below 5", document("03 64 00 04 00 00 00"), errc::syntax, 7},
        {"elements end before the declared size", bytes("06 00 00 00 00 00"), errc::syntax, 4},
        {"elements do not end at the final 0x00", bytes("05 00 00 00 0a"), errc::syntax, 4},
        {"unknown type byte", document("14 61 00"), errc::syntax, 4},
        {"type byte 0x00 is not a type", document("00 61 00"), errc::syntax, 4},
        {"string size below 1", document("02 61 00 00 00 00 00"), errc::syntax, 7},
        {"string not ended by 0x00", document("02 61 00 02 00 00 00 62 63"), errc::syntax, 12},
        {"key cstring runs past its document", bytes("08 00 00 00 0a 61 61 00"), errc::syntax,
         5},
        {"int32 runs past its document", bytes("0a 00 00 00 10 61 00 01 00 00"), errc::syntax,
         7},
        {"string runs past its document", document("02 61 00 09 00 00 00 62 00"), errc::syntax,
         7},
        {"embedded document runs past its document", document("03 64 00 06 00 00 00 00"),
         errc::syntax, 7},
        {"regex cstring runs past its document", bytes("0a 00 00 00 0b 72 00 61 00 00"),
         errc::syntax, 9},
        {"bool byte other than 0 and 1", document("08 61 00 02"), errc::syntax, 7},
        {"negative binary size", document("05 61 00 ff ff ff ff 00"), errc::syntax, 7},
        {"binary runs past its document", document("05 61 00 02 00 00 00 00 ff"), errc::syntax,
         7},
        {"old binary inner size is not size - 4", document("05 61 00 05 00 00 00 02 02 00 00 00 78"),
         errc::syntax, 12},
        {"old binary shorter than its inner size", document("05 61 00 03 00 00 00 02 01 02 03"),
         errc::syntax, 12},
        {"code with scope total size above its parts",
         document("0f 61 00 10 00 00 00 02 00 00 00 63 00 05 00 00 00 00 ff"), errc::syntax, 7},
        {"code with scope total size below its parts",
         document("0f 61 00 0e 00 00 00 02 00 00 00 63 00 05 00 00 00 00"), errc::syntax, 17},
        {"code with scope string malformed",
         document("0f 61 00 0f 00 00 00 02 00 00 00 63 63 05 00 00 00 00"), errc::syntax, 16},
        {"code with scope document malformed",
         document("0f 61 00 0f 00 00 00 02 00 00 00 63 00 05 00 00 00 01"), errc::syntax, 21},
        {"DBPointer string malformed",
         document("0c 61 00 00 00 00 00 00 01 02 03 04 05 06 07 08 09 0a 0b"), errc::syntax, 7},
        {"DBPointer id runs past its document", document("0c 61 00 02 00 00 00 63 00 00 01"),
         errc::syntax, 13},
    });
}

// Spec "Reading: well-formedness": ill-formed UTF-8 is `syntax`, at the first bad byte.
BOOST_AUTO_TEST_CASE(ill_formed_utf8_is_syntax) {
    check_failures({
        {"string", document("02 61 00 03 00 00 00 78 ff 00"), errc::syntax, 12},
        {"key", document("0a 61 ff 00"), errc::syntax, 6},
        {"surrogate in a key", document("0a ed a0 80 00"), errc::syntax, 5},
        {"regex pattern", document("0b 72 00 ff 00 00"), errc::syntax, 7},
        {"regex options", document("0b 72 00 00 c3 00"), errc::syntax, 8},
        {"JavaScript code", document("0d 61 00 02 00 00 00 c0 00"), errc::syntax, 11},
        {"symbol", document("0e 61 00 02 00 00 00 80 00"), errc::syntax, 11},
        {"DBPointer string",
         document("0c 61 00 02 00 00 00 ff 00 00 01 02 03 04 05 06 07 08 09 0a 0b"),
         errc::syntax, 11},
        {"code with scope string",
         document("0f 61 00 0f 00 00 00 02 00 00 00 ff 00 05 00 00 00 00"), errc::syntax, 15},
        {"code with scope key",
         document("0f 61 00 12 00 00 00 02 00 00 00 63 00 08 00 00 00 0a ff 00 00"),
         errc::syntax, 22},
    });
}

// Spec "Wire format": bytes after the root document are `trailing_data`.
BOOST_AUTO_TEST_CASE(bytes_after_the_root_are_trailing_data) {
    BOOST_TEST(fails_at<bq::doc>(bytes("05 00 00 00 00 00"), errc::trailing_data, 5));
}

// Spec "Reading": the input ends before a declared size.
BOOST_AUTO_TEST_CASE(truncated_input_is_unexpected_end) {
    check_failures({
        {"inside the root size", bytes("05 00"), errc::unexpected_end, 2},
        {"no input", "", errc::unexpected_end, 0},
        {"inside a string", bytes("0e 00 00 00 02 61 00 02 00 00"), errc::unexpected_end, 10},
        {"inside a nested document", bytes("16 00 00 00 03 64 00 0e 00 00 00 02 78 00"),
         errc::unexpected_end, 14},
    });
}

// Spec "Reading": for sized input, a size beyond the remaining input fails at once.
BOOST_AUTO_TEST_CASE(a_huge_root_size_on_sized_input_fails_at_once) {
    auto const data = bytes("ff ff ff 7f 0a 61 00 00 00 00");
    auto const result = bq::bson::read(data);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error() == bq::bson::read_error{{errc::unexpected_end, 10}}));
}

// Spec "Reading: limits": `max_depth` + 1 nested documents and arrays fail; the root is one.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_counts_nested_documents, Tree, documents) {
    auto const nested = document("03 64 00 0d 00 00 00 04 6c 00 05 00 00 00 00 00");
    BOOST_TEST(bq::test::bson::read<Tree>(nested, {.max_depth = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(nested, errc::depth_limit, 14, {.max_depth = 2}));
    BOOST_TEST(fails_at<Tree>(nested, errc::depth_limit, 7, {.max_depth = 1}));
}

// Spec "Reading: limits": each Entry counts one; the root counts too (UBJSON convention).
BOOST_AUTO_TEST_CASE_TEMPLATE(the_entry_limit_counts_each_entry, Tree, documents) {
    auto const data = document("02 61 00 02 00 00 00 31 00 02 62 00 02 00 00 00 32 00");
    BOOST_TEST(bq::test::bson::read<Tree>(data, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>(data, errc::entry_limit, 13, {.max_entries = 2}));
    auto const nested = document("03 64 00 0b 00 00 00 0a 78 00 0a 79 00 00");
    BOOST_TEST(bq::test::bson::read<Tree>(nested, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>(nested, errc::entry_limit, 14, {.max_entries = 3}));
}

// Spec "Public API": reader input is any `byte_element_range`.
BOOST_AUTO_TEST_CASE(input_is_any_range_of_byte_elements) {
    auto const expected = bq::make_doc({{"a", "b"}});
    auto const data = bytes("0e 00 00 00 02 61 00 02 00 00 00 62 00 00");
    auto const as_bytes = std::as_bytes(std::span(data));
    BOOST_TEST((bq::bson::read(data) == expected));
    BOOST_TEST((bq::bson::read(std::string_view(data)) == expected));
    BOOST_TEST((bq::bson::read(as_bytes) == expected));
    BOOST_TEST((bq::bson::read(bq::test::input_only(as_bytes)) == expected));
    BOOST_TEST((bq::bson::read(bq::test::input_only(std::string_view(data))) == expected));
}

// Spec "Public API": allocator overloads.
BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    std::string const key = "a key too long for the small string buffer";
    std::string const payload = "a payload too long for the inline buffer";
    auto const data = document("04" + bq::test::bson::hex(std::as_bytes(std::span(key))) +
                               " 00 35 00 00 00 02 30 00 29 00 00 00" +
                               bq::test::bson::hex(std::as_bytes(std::span(payload))) +
                               " 00 00");
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::optional<bq::test::pmr_doc> result;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    result = bq::bson::read<bq::test::pmr_doc>(data, {}, allocator).value();
    BOOST_TEST((bq::bson::read<bq::test::pmr_doc>(data, allocator).value() == *result));
    BOOST_TEST((bq::bson::read<bq::test::pmr_doc>(data, bq::format::native, allocator).value() ==
                *result));
    BOOST_TEST((bq::bson::read<bq::test::pmr_doc>(data, bq::format::native, {}, allocator).value() ==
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

// Spec "Public API": only allocator exceptions propagate.
BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    std::string const payload(40, 'p');
    auto const data =
        document("02 61 00 29 00 00 00 " + bq::test::bson::hex(std::as_bytes(std::span(payload))) +
                 " 00");
    bq::test::switchable_resource failing;
    failing.failing = true;
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::bson::read<bq::test::pmr_doc>(data, {}, allocator),
                      std::bad_alloc);
}

BOOST_AUTO_TEST_SUITE_END()
