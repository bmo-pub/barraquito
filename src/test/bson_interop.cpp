#include <bq/doc.hpp>
#include <bq/format/bson.hpp>
#include <bq/make_tree.hpp>

#include "bson_support.hpp"
#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

// Inline cases are written from the bsonspec.org grammar; each names its spec rule.

namespace {

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::profile::interop_t;
using bq::test::documents;
using bq::test::bson::document;
using bq::test::bson::interop_reads_as;
using bq::test::bson::interop_round_trips;
using bq::test::bson::interop_write_fails_at;
using bq::test::bson::written_hex;

template <class Tree>
Tree typed(std::string_view payload, std::string_view type) {
    return bq::make_tree<Tree>({{bq::self, payload}, {"$bq:t", type}});
}

std::string hex(std::string_view data) {
    return bq::test::binary::hex(std::as_bytes(std::span(data)));
}

template <class Tree>
Tree binary(std::string_view payload, std::string_view subtype) {
    return bq::make_tree<Tree>({{bq::self, payload}, {"$bq:t", "binData"}, {"$bq:x", subtype}});
}

// A root document with one member `a`.
template <class Tree>
Tree member(Tree const& value) {
    return bq::make_tree<Tree>({{"a", value}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(bson_interop)

// Spec "Interop Profile: Integers": int32 is `int` at any value, Payload decimal.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_int32_is_an_int, Tree, documents) {
    auto const input = document("10 61 00 fe ff ff ff");
    BOOST_TEST(interop_reads_as(input, member(typed<Tree>("-2", "int"))));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

// Spec "Interop Profile: Scalars": each type with its name and Payload, written back byte for byte.
BOOST_AUTO_TEST_CASE_TEMPLATE(each_scalar_type_reads_typed_and_writes_back, Tree, documents) {
    struct scalar {
        std::string_view element;
        std::string_view payload;
        std::string_view type;
    };
    for (auto const& [element, payload, type] : {
             scalar{"01 61 00 9a 99 99 99 99 99 b9 3f", "0.1", "double"},
             scalar{"01 61 00 00 00 00 00 00 00 f0 7f", "inf", "double"},
             scalar{"01 61 00 00 00 00 00 00 00 f0 ff", "-inf", "double"},
             scalar{"01 61 00 00 00 00 00 00 00 f8 7f", "nan", "double"},
             scalar{"10 61 00 ff ff ff 7f", "2147483647", "int"},
             scalar{"10 61 00 00 00 00 80", "-2147483648", "int"},
             scalar{"12 61 00 01 00 00 00 00 00 00 00", "1", "long"},
             scalar{"12 61 00 ff ff ff ff ff ff ff 7f", "9223372036854775807", "long"},
             scalar{"08 61 00 01", "true", "bool"},
             scalar{"08 61 00 00", "false", "bool"},
             scalar{"07 61 00 00 01 02 03 04 05 06 07 08 09 0a fb", "000102030405060708090afb",
                    "objectId"},
             scalar{"09 61 00 ff ff ff ff ff ff ff ff", "-1", "date"},
             scalar{"13 61 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 40 30",
                    "01000000000000000000000000004030", "decimal"},
             scalar{"0a 61 00", "", "null"},
             scalar{"06 61 00", "", "undefined"},
             scalar{"ff 61 00", "", "minKey"},
             scalar{"7f 61 00", "", "maxKey"},
             scalar{"0d 61 00 02 00 00 00 66 00", "f", "javascript"},
             scalar{"0e 61 00 02 00 00 00 73 00", "s", "symbol"},
         }) {
        BOOST_TEST_CONTEXT(type << " " << payload) {
            BOOST_TEST(interop_reads_as(document(element), member(typed<Tree>(payload, type))));
            BOOST_TEST(interop_round_trips<Tree>(document(element)));
        }
    }
}

// Spec "Interop Profile: Names": strings are untyped text; `string` is accepted on write.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_is_untyped_text, Tree, documents) {
    auto const input = document("02 61 00 02 00 00 00 62 00");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({{"a", "b"}})));
    BOOST_TEST(interop_round_trips<Tree>(input));
    BOOST_TEST(written_hex<interop_t>(member(typed<Tree>("b", "string"))) == hex(input));
}

// Spec "Interop Profile: Writing: Values": `objectId` and `decimal` accept either case.
BOOST_AUTO_TEST_CASE_TEMPLATE(hex_payloads_accept_uppercase_on_write, Tree, documents) {
    BOOST_TEST(
        written_hex<interop_t>(member(typed<Tree>("000102030405060708090AFB", "objectId"))) ==
        hex(document("07 61 00 00 01 02 03 04 05 06 07 08 09 0a fb")));
    BOOST_TEST(written_hex<interop_t>(
                   member(typed<Tree>("0100000000000000000000000000403A", "decimal"))) ==
               hex(document("13 61 00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 40 3a")));
}

// Spec "Interop Profile: Writing: Values": a Payload not valid for its type is `invalid_value`.
BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_scalar_payloads_fail, Tree, documents) {
    struct scalar {
        std::string_view payload;
        std::string_view type;
    };
    for (auto const& [payload, type] : {
             scalar{"2147483648", "int"},
             scalar{"-2147483649", "int"},
             scalar{"9223372036854775808", "long"},
             scalar{"-9223372036854775809", "long"},
             scalar{"9223372036854775808", "date"},
             scalar{"01", "int"},
             scalar{"", "int"},
             scalar{"1.5", "long"},
             scalar{"+1", "double"},
             scalar{"one", "double"},
             scalar{"", "double"},
             scalar{"True", "bool"},
             scalar{"1", "bool"},
             scalar{"000102030405060708090a", "objectId"},
             scalar{"000102030405060708090a0g", "objectId"},
             scalar{"0100000000000000000000000000403", "decimal"},
             scalar{"x", "null"},
             scalar{"x", "undefined"},
             scalar{"x", "minKey"},
             scalar{"x", "maxKey"},
         }) {
        BOOST_TEST_CONTEXT(type << " " << payload) {
            auto const tree = member(typed<Tree>(payload, type));
            BOOST_TEST(interop_write_fails_at(tree) == &tree.children().begin()->second);
        }
    }
}

// Spec "Interop Profile: Binary": `binData`, the subtype as `$bq:x`; subtype 0 has none.
BOOST_AUTO_TEST_CASE_TEMPLATE(binary_keeps_its_subtype, Tree, documents) {
    auto const subtype_0 = document("05 61 00 02 00 00 00 00 01 ff");
    BOOST_TEST(interop_reads_as(subtype_0, member(typed<Tree>("\x01\xff", "binData"))));
    auto const subtype_4 = document("05 61 00 01 00 00 00 04 07");
    BOOST_TEST(interop_reads_as(subtype_4, member(binary<Tree>("\x07", "4"))));
    auto const subtype_128 = document("05 61 00 00 00 00 00 80");
    BOOST_TEST(interop_reads_as(subtype_128, member(binary<Tree>("", "128"))));
    for (auto const& input : {subtype_0, subtype_4, subtype_128}) {
        BOOST_TEST(interop_round_trips<Tree>(input));
    }
}

// Spec "Wire format: Binary subtype 2": the inner size is dropped on read and written back.
BOOST_AUTO_TEST_CASE_TEMPLATE(old_binary_drops_and_rewrites_its_inner_size, Tree, documents) {
    auto const input = document("05 61 00 06 00 00 00 02 02 00 00 00 61 62");
    BOOST_TEST(interop_reads_as(input, member(binary<Tree>("ab", "2"))));
    BOOST_TEST(interop_round_trips<Tree>(input));
    BOOST_TEST(
        bq::test::bson::interop_read<Tree>(document("05 61 00 06 00 00 00 02 03 00 00 00 61 62"))
            .error()
            .code == bq::format::bson::read_errc::syntax);
}

// Spec "Interop Profile: Writing: Binary": one `$bq:x`, decimal 0 … 255, only on `binData`.
BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_subtypes_fail, Tree, documents) {
    for (auto const subtype : {"256", "-1", "04", "x", ""}) {
        BOOST_TEST_CONTEXT(subtype) {
            auto const tree = member(binary<Tree>("", subtype));
            BOOST_TEST(interop_write_fails_at(tree) ==
                       &std::next(tree.children().begin()->second.children().begin())->second);
        }
    }
    auto const on_string =
        member(bq::make_tree<Tree>({{bq::self, "b"}, {"$bq:t", "string"}, {"$bq:x", "4"}}));
    BOOST_TEST(interop_write_fails_at(on_string) != nullptr);
    auto const untyped = member(bq::make_tree<Tree>({{bq::self, "b"}, {"$bq:x", "4"}}));
    BOOST_TEST(interop_write_fails_at(untyped) != nullptr);
    auto const twice = member(bq::make_tree<Tree>({{bq::self, ""},
                                                   {"$bq:t", "binData"},
                                                   {bq::append("$bq:x"sv), "4"},
                                                   {bq::append("$bq:x"sv), "5"}}));
    BOOST_TEST(interop_write_fails_at(twice) != nullptr);
}

// Spec "Interop Profile: Structural types": `$bq:{timestamp}` with `time` (high 32 bits) and
// `increment` (low 32 bits).
BOOST_AUTO_TEST_CASE_TEMPLATE(a_timestamp_is_a_mapping, Tree, documents) {
    auto const input = document("11 61 00 02 00 00 00 01 00 00 00");
    BOOST_TEST(interop_reads_as(
        input, member(bq::make_tree<Tree>(
                   {{bq::self, "$bq:{timestamp}"}, {"time", "1"}, {"increment", "2"}}))));
    BOOST_TEST(interop_round_trips<Tree>(input));
    auto const largest = document("11 61 00 ff ff ff ff ff ff ff ff");
    BOOST_TEST(
        interop_reads_as(largest, member(bq::make_tree<Tree>({{bq::self, "$bq:{timestamp}"},
                                                              {"time", "4294967295"},
                                                              {"increment", "4294967295"}}))));
    BOOST_TEST(interop_round_trips<Tree>(largest));
}

// Spec "Interop Profile: Writing: Structural types": exactly `time` then `increment`, untyped,
// each decimal 0 … 2^32 − 1.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_timestamp_needs_its_exact_children, Tree, documents) {
    auto const timestamp = [](std::string_view time, std::string_view increment) {
        return member(bq::make_tree<Tree>(
            {{bq::self, "$bq:{timestamp}"}, {"time", time}, {"increment", increment}}));
    };
    for (auto const& [time, increment, failed] : {
             std::tuple("4294967296", "0", 0),
             std::tuple("0", "4294967296", 1),
             std::tuple("-1", "0", 0),
             std::tuple("01", "0", 0),
             std::tuple("", "0", 0),
         }) {
        BOOST_TEST_CONTEXT(time << " " << increment) {
            auto const tree = timestamp(time, increment);
            BOOST_TEST(
                interop_write_fails_at(tree) ==
                &std::next(tree.children().begin()->second.children().begin(), failed)->second);
        }
    }
    auto const reordered = member(
        bq::make_tree<Tree>({{bq::self, "$bq:{timestamp}"}, {"increment", "2"}, {"time", "1"}}));
    BOOST_TEST(interop_write_fails_at(reordered) ==
               &reordered.children().begin()->second.children().begin()->second);
    auto const typed_child = member(bq::make_tree<Tree>(
        {{bq::self, "$bq:{timestamp}"}, {"time", typed<Tree>("1", "int")}, {"increment", "2"}}));
    BOOST_TEST(interop_write_fails_at(typed_child) ==
               &typed_child.children().begin()->second.children().begin()->second);
    for (auto const& value : {
             bq::make_tree<Tree>(
                 {{bq::self, "$bq:{timestamp}"}, {"time", "1"}, {"increment", "2"}, {"x", "3"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:{timestamp}"}, {"time", "1"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:{timestamp}"}}),
             bq::make_tree<Tree>(
                 {{bq::self, "$bq:{timestamp}&a"}, {"time", "1"}, {"increment", "2"}}),
         }) {
        auto const tree = member(value);
        BOOST_TEST(interop_write_fails_at(tree) == &tree.children().begin()->second);
    }
}

// Spec "Interop Profile: Structural types": `$bq:{regex}` with `pattern` and `options`, untyped
// text, options as read; written sorted.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_regex_is_a_mapping, Tree, documents) {
    auto const regex = [](std::string_view pattern, std::string_view options) {
        return member(bq::make_tree<Tree>(
            {{bq::self, "$bq:{regex}"}, {"pattern", pattern}, {"options", options}}));
    };
    auto const input = document("0b 61 00 61 2a 00 69 6d 00");
    BOOST_TEST(interop_reads_as(input, regex("a*", "im")));
    BOOST_TEST(interop_round_trips<Tree>(input));
    auto const empty = document("0b 61 00 00 00");
    BOOST_TEST(interop_reads_as(empty, regex("", "")));
    BOOST_TEST(interop_round_trips<Tree>(empty));
    // pattern "$bq:x"
    auto const reserved = document("0b 61 00 24 62 71 3a 78 00 00");
    BOOST_TEST(interop_reads_as(reserved, regex("$$bq:x", "")));
    BOOST_TEST(interop_round_trips<Tree>(reserved));
    auto const unsorted = document("0b 61 00 61 00 78 75 73 6d 69 00");
    BOOST_TEST(interop_reads_as(unsorted, regex("a", "xusmi")));
    BOOST_TEST(written_hex<interop_t>(regex("a", "xusmi")) ==
               hex(document("0b 61 00 61 00 69 6d 73 75 78 00")));
}

// Spec "Interop Profile: Writing": regex options only `imsux`; parts are UTF-8 without `0x00`;
// exactly `pattern` then `options`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_regex_needs_valid_parts, Tree, documents) {
    using bq::format::bson::write_errc;
    auto const regex = [](std::string_view pattern, std::string_view options) {
        return member(bq::make_tree<Tree>(
            {{bq::self, "$bq:{regex}"}, {"pattern", pattern}, {"options", options}}));
    };
    auto const part = [](Tree const& tree, int at) {
        return &std::next(tree.children().begin()->second.children().begin(), at)->second;
    };
    for (auto const options : {"g"sv, "I"sv, "ig"sv, "i\0"sv}) {
        auto const tree = regex("a", options);
        BOOST_TEST(interop_write_fails_at(tree) == part(tree, 1));
    }
    auto const nul_pattern = regex("a\0b"sv, "");
    BOOST_TEST(interop_write_fails_at(nul_pattern) == part(nul_pattern, 0));
    auto const bad_pattern = regex("\xc3\x28", "");
    BOOST_TEST(interop_write_fails_at(bad_pattern, write_errc::invalid_text) ==
               part(bad_pattern, 0));
    auto const unescaped = regex("$bq:x", "");
    BOOST_TEST(interop_write_fails_at(unescaped) == part(unescaped, 0));
    auto const reordered =
        member(bq::make_tree<Tree>({{bq::self, "$bq:{regex}"}, {"options", ""}, {"pattern", "a"}}));
    BOOST_TEST(interop_write_fails_at(reordered) == part(reordered, 0));
    auto const extra = member(bq::make_tree<Tree>(
        {{bq::self, "$bq:{regex}"}, {"pattern", "a"}, {"options", ""}, {"x", ""}}));
    BOOST_TEST(interop_write_fails_at(extra) == &extra.children().begin()->second);
}

// Spec "Interop Profile: Deprecated types": `dbPointer` and `javascriptWithScope` hold their raw
// value bytes and are written back verbatim.
BOOST_AUTO_TEST_CASE_TEMPLATE(raw_types_keep_their_value_bytes, Tree, documents) {
    // DBPointer: string "b", ObjectId 01 … 0c.
    auto const pointer_value = "02 00 00 00 62 00 01 02 03 04 05 06 07 08 09 0a 0b 0c"sv;
    auto const pointer = document("0c 61 00"s + std::string(pointer_value));
    BOOST_TEST(interop_reads_as(
        pointer, member(typed<Tree>(bq::test::binary::bytes(pointer_value), "dbPointer"))));
    BOOST_TEST(interop_round_trips<Tree>(pointer));
    // Code with scope: total 18, code "x", scope {"y": null}.
    auto const scope_value = "12 00 00 00 02 00 00 00 78 00 08 00 00 00 0a 79 00 00"sv;
    auto const scope = document("0f 61 00"s + std::string(scope_value));
    BOOST_TEST(interop_reads_as(
        scope, member(typed<Tree>(bq::test::binary::bytes(scope_value), "javascriptWithScope"))));
    BOOST_TEST(interop_round_trips<Tree>(scope));
}

// Spec "Interop Profile: Writing: Deprecated raw types": inner sizes must match the Payload size.
BOOST_AUTO_TEST_CASE_TEMPLATE(raw_types_with_bad_inner_sizes_fail, Tree, documents) {
    for (auto const& [value, type] : {
             std::pair("03 00 00 00 62 00 01 02 03 04 05 06 07 08 09 0a 0b 0c", "dbPointer"),
             std::pair("01 00 00 00 62 00 01 02 03 04 05 06 07 08 09 0a 0b 0c", "dbPointer"),
             std::pair("00 00 00 00 01 02 03 04 05 06 07 08 09 0a 0b 0c", "dbPointer"),
             std::pair("02 00 00 00 62 00 01 02 03 04 05 06 07 08 09 0a 0b", "dbPointer"),
             std::pair("02 00 00 00 62 01 01 02 03 04 05 06 07 08 09 0a 0b 0c", "dbPointer"),
             std::pair("", "dbPointer"),
             std::pair("13 00 00 00 02 00 00 00 78 00 08 00 00 00 0a 79 00 00",
                       "javascriptWithScope"),
             std::pair("12 00 00 00 03 00 00 00 78 00 08 00 00 00 0a 79 00 00",
                       "javascriptWithScope"),
             std::pair("12 00 00 00 02 00 00 00 78 00 09 00 00 00 0a 79 00 00",
                       "javascriptWithScope"),
             std::pair("12 00 00 00 02 00 00 00 78 01 08 00 00 00 0a 79 00 00",
                       "javascriptWithScope"),
             std::pair("12 00 00 00 02 00 00 00 78 00 08 00 00 00 0a 79 00 01",
                       "javascriptWithScope"),
             std::pair("08 00 00 00 ff ff ff ff", "javascriptWithScope"),
             std::pair("02 00 00", "javascriptWithScope"),
         }) {
        BOOST_TEST_CONTEXT(type << " " << value) {
            auto const tree = member(typed<Tree>(bq::test::binary::bytes(value), type));
            BOOST_TEST(interop_write_fails_at(tree) == &tree.children().begin()->second);
        }
    }
}

// Spec "Interop Profile: Containers": `$bq:[]` sequences with empty Keys; `$bq:{}` only when empty.
BOOST_AUTO_TEST_CASE_TEMPLATE(containers_have_descriptors, Tree, documents) {
    auto const input =
        document("04 61 00 14 00 00 00 10 30 00 01 00 00 00 04 31 00 05 00 00 00 00 00"
                 "03 62 00 05 00 00 00 00"
                 "03 63 00 0e 00 00 00 02 64 00 02 00 00 00 65 00 00");
    auto const expected = bq::make_tree<Tree>({
        {"a",
         {{bq::self, "$bq:[]"},
          {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
          {bq::append(""sv), {{bq::self, "$bq:[]"}}}}},
        {"b", {{bq::self, "$bq:{}"}}},
        {"c", {{"d", "e"}}},
    });
    BOOST_TEST(interop_reads_as(input, expected));
    BOOST_TEST(interop_round_trips<Tree>(input));
    BOOST_TEST(interop_reads_as(document(""), bq::make_tree<Tree>({{bq::self, "$bq:{}"}})));
    BOOST_TEST(interop_round_trips<Tree>(document("")));
}

// Spec "Interop Profile: Writing": a mapping may also carry `$bq:{}` beside its Children.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_mapping_descriptor_beside_children_is_accepted, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "$bq:{}"}, {"d", "e"}});
    BOOST_TEST(written_hex<interop_t>(tree) == hex(document("02 64 00 02 00 00 00 65 00")));
    BOOST_TEST(written_hex<interop_t>(member(tree)) ==
               hex(document("03 61 00 0e 00 00 00 02 64 00 02 00 00 00 65 00 00")));
}

// Spec "Interop Profile: Escape": `$`ⁿ`bq:…` Keys and text get one more `$` on read, one less on
// write.
BOOST_AUTO_TEST_CASE_TEMPLATE(reserved_keys_and_text_are_escaped, Tree, documents) {
    // {"$bq:k": "$$bq:v", "$k": "$v"}
    auto const input = document("02 24 62 71 3a 6b 00 07 00 00 00 24 24 62 71 3a 76 00"
                                "02 24 6b 00 03 00 00 00 24 76 00");
    BOOST_TEST(interop_reads_as(input, bq::make_tree<Tree>({{"$$bq:k", "$$$bq:v"}, {"$k", "$v"}})));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

// Spec "Interop Profile: Writing: Root": a mapping without a qualifier.
BOOST_AUTO_TEST_CASE_TEMPLATE(only_a_plain_mapping_is_a_root, Tree, documents) {
    for (auto const& root : {
             bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "x"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:[]"}}),
             typed<Tree>("1", "int"),
             bq::make_tree<Tree>({{bq::self, "x"}}),
             Tree(),
             bq::make_tree<Tree>(
                 {{bq::self, "$bq:{timestamp}"}, {"time", "1"}, {"increment", "2"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:{}&a"}, {"k", "v"}}),
         }) {
        BOOST_TEST(interop_write_fails_at(root) == &root);
    }
}

// Spec "Interop Profile: Writing: Text": text and Keys must be well-formed UTF-8.
BOOST_AUTO_TEST_CASE_TEMPLATE(ill_formed_utf8_is_invalid_text, Tree, documents) {
    using bq::format::bson::write_errc;
    auto const bad = "\xc3\x28"sv;
    for (auto const& tree : {
             member(bq::make_tree<Tree>({{bq::self, bad}})),
             member(typed<Tree>(bad, "string")),
             member(typed<Tree>(bad, "javascript")),
             member(typed<Tree>(bad, "symbol")),
         }) {
        BOOST_TEST(interop_write_fails_at(tree, write_errc::invalid_text) ==
                   &tree.children().begin()->second);
    }
    auto const key = bq::make_tree<Tree>({{bad, "v"}});
    BOOST_TEST(interop_write_fails_at(key, write_errc::invalid_text) ==
               &key.children().begin()->second);
}

// Spec "Interop Profile: Writing: Text": `0x00` in a Key is `invalid_value`; text may hold it.
BOOST_AUTO_TEST_CASE_TEMPLATE(nul_is_invalid_in_keys_only, Tree, documents) {
    auto const key = bq::make_tree<Tree>({{"a\0b"sv, "v"}});
    BOOST_TEST(interop_write_fails_at(key) == &key.children().begin()->second);
    auto const input = document("02 61 00 04 00 00 00 62 00 63 00");
    BOOST_TEST(interop_reads_as(input, member(bq::make_tree<Tree>({{bq::self, "b\0c"sv}}))));
    BOOST_TEST(interop_round_trips<Tree>(input));
}

// Spec "Interop Profile: Writing: Accepted names": every other name is `invalid_value`.
BOOST_AUTO_TEST_CASE_TEMPLATE(other_names_fail, Tree, documents) {
    for (auto const name : {"str", "bin", "int32", "int64", "float64", "float", "num", "integer",
                            "timestamp", "regex", "Int", ""}) {
        BOOST_TEST_CONTEXT(name) {
            auto const tree = member(typed<Tree>("1", name));
            BOOST_TEST(interop_write_fails_at(tree) ==
                       &tree.children().begin()->second.children().begin()->second);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const second_extension_then_anchor =
        member(bq::make_tree<Tree>({{bq::self, ""},
                                    {"$bq:t", "binData"},
                                    {bq::append("$bq:x"sv), "4"},
                                    {bq::append("$bq:x"sv), "5"},
                                    {"$bq:a", "p"}}));
    BOOST_TEST(
        interop_write_fails_at(second_extension_then_anchor) ==
        &std::next(second_extension_then_anchor.children().begin()->second.children().begin(), 2)
             ->second);
    auto const repeat_then_anchor = member(bq::make_tree<Tree>({{bq::self, "1"},
                                                                {bq::append("$bq:t"sv), "int"},
                                                                {bq::append("$bq:t"sv), "int"},
                                                                {"$bq:a", "p"}}));
    BOOST_TEST(interop_write_fails_at(repeat_then_anchor) ==
               &std::next(repeat_then_anchor.children().begin()->second.children().begin())
                    ->second);
}

// Spec "Interop Profile: Writing: Rejected": other Annotations, Typed Value Keys, a Payload beside
// Children, keyed sequence elements, other qualifiers.
BOOST_AUTO_TEST_CASE_TEMPLATE(other_annotations_fail, Tree, documents) {
    auto const anchored = member(bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:a", "x"}}));
    BOOST_TEST(interop_write_fails_at(anchored) ==
               &anchored.children().begin()->second.children().begin()->second);
    auto const typed_key = bq::make_tree<Tree>({{"$bq:(int)5", "v"}});
    BOOST_TEST(interop_write_fails_at(typed_key) == &typed_key.children().begin()->second);
    auto const attribute_beside_members =
        member(bq::make_tree<Tree>({{"$bq:t", "int"}, {"k", "1"}}));
    BOOST_TEST(interop_write_fails_at(attribute_beside_members) != nullptr);
    auto const keyed_element = member(bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"k", "v"}}));
    BOOST_TEST(interop_write_fails_at(keyed_element) ==
               &keyed_element.children().begin()->second.children().begin()->second);
    for (auto const& value : {
             bq::make_tree<Tree>({{bq::self, "$bq:*x"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:a"}}),
             bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:[int]"}, {"", "v"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:{x}"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:[]&a"}}),
             bq::make_tree<Tree>({{bq::self, "$bq:{"}}),
             bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", {{"x", "int"}}}}),
         }) {
        auto const tree = member(value);
        BOOST_TEST(interop_write_fails_at(tree) != nullptr);
    }
}

// Spec "Writing: measure, then write": a failure deep in a Tree writes no bytes.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_deep_failure_leaves_the_output_untouched, Tree, documents) {
    auto const bad = typed<Tree>("2147483648", "int");
    auto const tree = bq::make_tree<Tree>({
        {"first", "text"},
        {"a",
         {{"b",
           {{bq::self, "$bq:[]"}, {bq::append(""sv), "x"}, {bq::append(""sv), {{"c", bad}}}}}}},
    });
    auto const* const failed = &std::next(std::next(tree.children().begin())
                                              ->second.children()
                                              .begin()
                                              ->second.children()
                                              .begin())
                                    ->second.children()
                                    .begin()
                                    ->second;
    std::vector<std::byte> out;
    auto const result = bq::bson.write(
        tree, std::ranges::subrange(std::back_inserter(out), std::unreachable_sentinel),
        bq::profile::interop);
    BOOST_REQUIRE(!result);
    BOOST_TEST((result.error() == bq::format::bson::write_error{
                                      {bq::format::bson::write_errc::invalid_value, 0}, failed}));
    BOOST_TEST(out.empty());
}

// Spec "Reading: well-formedness and limits": the root, each element and each Attribute count.
BOOST_AUTO_TEST_CASE_TEMPLATE(attributes_count_as_entries, Tree, documents) {
    auto const input = document("10 61 00 01 00 00 00");
    BOOST_TEST(interop_reads_as(input, member(typed<Tree>("1", "int")), {.max_entries = 3}));
    BOOST_TEST((bq::test::bson::interop_read<Tree>(input, {.max_entries = 2}).error() ==
                bq::format::bson::read_error{bq::format::bson::read_errc::entry_limit, 4}));
    auto const timestamp = document("11 61 00 02 00 00 00 01 00 00 00");
    BOOST_TEST(bq::test::bson::interop_read<Tree>(timestamp, {.max_entries = 4}).has_value());
    BOOST_TEST((bq::test::bson::interop_read<Tree>(timestamp, {.max_entries = 3}).error() ==
                bq::format::bson::read_error{bq::format::bson::read_errc::entry_limit, 4}));
}

BOOST_AUTO_TEST_SUITE_END()
