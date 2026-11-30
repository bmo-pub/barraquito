#include <bq/doc.hpp>
#include <bq/format/toml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "support.hpp"
#include "toml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::toml::reads_as;

using errc = bq::format::toml::read_errc;

template <class Tree>
bool fails_at(std::string_view text, errc expected, std::size_t offset, std::size_t line,
              std::size_t column, bq::format::toml::read_options options = {}) {
    auto const result = bq::toml.read<Tree>(text, options);
    if (result.has_value()) {
        return false;
    }
    auto const& error = result.error();
    BOOST_TEST_MESSAGE("error " << error.code.message() << " at " << error.offset << " "
                                << error.line << ":" << error.column);
    return error == bq::format::toml::read_error{{expected, offset}, line, column};
}

template <class Tree>
bool token_reads_as_itself(std::string_view token) {
    auto const text = "v = " + std::string(token) + "\n";
    return reads_as(text, bq::make_tree<Tree>({{"v", token}}));
}

template <class Tree>
bool token_fails_at(std::string_view token, std::size_t offset_in_token) {
    auto const text = "v = " + std::string(token) + "\n";
    return fails_at<Tree>(text, errc::syntax, 4 + offset_in_token, 1, 5 + offset_in_token);
}

} // namespace

BOOST_AUTO_TEST_SUITE(toml_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(key_value_pairs_and_tables_are_entries_in_first_appearance_order,
                              Tree, documents) {
    BOOST_TEST(reads_as("[a]\nx = \"1\"\n[b]\n[a.c]\ny = \"2\"\n",
                        bq::make_tree<Tree>({
                            {"a", {{"x", "1"}, {"c", {{"y", "2"}}}}},
                            {"b"},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(header_paths_create_implicit_tables, Tree, documents) {
    BOOST_TEST(
        reads_as("[tool . \"my tool\".'ruff']\nline-length = 88\n[tool]\nname = \"t\"\n",
                 bq::make_tree<Tree>({
                     {"tool", {{"my tool", {{"ruff", {{"line-length", "88"}}}}}, {"name", "t"}}},
                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(comments_white_space_and_newlines_are_skipped, Tree, documents) {
    BOOST_TEST(reads_as("# top\r\n\n  a = \"1\" # after\t\xC3\xA9\n\t[ t ] # header\r\nb = \"2\"",
                        bq::make_tree<Tree>({{"a", "1"}, {"t", {{"b", "2"}}}})));
    BOOST_TEST(reads_as("", Tree()));
    BOOST_TEST(reads_as("# only a comment", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_in_every_style_are_their_value, Tree, documents) {
    BOOST_TEST(reads_as("basic = \"a\\tb\\\"\\\\\\b\\f\\n\\r\\u00E9\\U0001F600\"\n"
                        "literal = 'C:\\x \"q\"'\n"
                        "multi = \"\"\"\none\n\ttwo\"\"\"\n"
                        "joined = \"\"\"a \\  \n\n   b\\\r\n\"\"\"\n"
                        "crlf = \"\"\"a\r\nb\"\"\"\n"
                        "quotes = \"\"\"\"\"a\"\"\"\"\"\n"
                        "literal_multi = '''\r\nx\\\n'y'''''\n"
                        "\"quoted key\" = 'v'\n"
                        "'literal key' = \"\"\n",
                        bq::make_tree<Tree>({
                            {"basic", "a\tb\"\\\b\f\n\r\xC3\xA9\xF0\x9F\x98\x80"},
                            {"literal", "C:\\x \"q\""},
                            {"multi", "one\n\ttwo"},
                            {"joined", "a b"},
                            {"crlf", "a\r\nb"},
                            {"quotes", "\"\"a\"\""},
                            {"literal_multi", "x\\\n'y''"},
                            {"quoted key", "v"},
                            {"literal key"},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(native_reading_keeps_the_token_of_other_values, Tree, documents) {
    BOOST_TEST(reads_as("port = 8080\non = true\npi = -3.14\n",
                        bq::make_tree<Tree>({{"port", "8080"}, {"on", "true"}, {"pi", "-3.14"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(integers_keep_their_exact_token, Tree, documents) {
    for (auto const token :
         {"0"sv, "+0"sv, "-0"sv, "42"sv, "+17"sv, "-17"sv, "1_000"sv, "5_349_221"sv, "0xDEADbeef"sv,
          "0xdead_beef"sv, "0x1F"sv, "0o755"sv, "0o0_1"sv, "0b1101_0101"sv, "9223372036854775808"sv,
          "-99999999999999999999999999"sv}) {
        BOOST_TEST(token_reads_as_itself<Tree>(token), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_integers_are_syntax_at_the_first_wrong_character, Tree,
                              documents) {
    BOOST_TEST(token_fails_at<Tree>("01", 1));
    BOOST_TEST(token_fails_at<Tree>("+01", 2));
    BOOST_TEST(token_fails_at<Tree>("1__0", 2));
    BOOST_TEST(token_fails_at<Tree>("1_", 2));
    BOOST_TEST(token_fails_at<Tree>("_1", 0));
    BOOST_TEST(token_fails_at<Tree>("0x", 2));
    BOOST_TEST(token_fails_at<Tree>("0x_1", 2));
    BOOST_TEST(token_fails_at<Tree>("+0x1", 2));
    BOOST_TEST(token_fails_at<Tree>("0o8", 2));
    BOOST_TEST(token_fails_at<Tree>("0b102", 4));
    BOOST_TEST(token_fails_at<Tree>("0X1", 1));
    BOOST_TEST(token_fails_at<Tree>("1a", 1));
    BOOST_TEST(token_fails_at<Tree>("+", 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(floats_and_booleans_keep_their_exact_token, Tree, documents) {
    for (auto const token :
         {"+1.0"sv, "3.1415"sv, "-0.01"sv, "5e+22"sv, "1e06"sv, "-2E-2"sv, "6.626e-34"sv,
          "224_617.445_991"sv, "0.0"sv, "-0e0"sv, "1.000_000_000_000_000_000_1"sv, "inf"sv,
          "+inf"sv, "-inf"sv, "nan"sv, "+nan"sv, "-nan"sv, "true"sv, "false"sv}) {
        BOOST_TEST(token_reads_as_itself<Tree>(token), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_floats_and_booleans_are_syntax_at_the_first_wrong_character,
                              Tree, documents) {
    BOOST_TEST(token_fails_at<Tree>(".5", 0));
    BOOST_TEST(token_fails_at<Tree>("5.", 2));
    BOOST_TEST(token_fails_at<Tree>("1.e2", 2));
    BOOST_TEST(token_fails_at<Tree>("1._5", 2));
    BOOST_TEST(token_fails_at<Tree>("01.5", 1));
    BOOST_TEST(token_fails_at<Tree>("1e", 2));
    BOOST_TEST(token_fails_at<Tree>("1e+", 3));
    BOOST_TEST(token_fails_at<Tree>("1.5e2.0", 5));
    BOOST_TEST(token_fails_at<Tree>("infinity", 3));
    BOOST_TEST(token_fails_at<Tree>("NaN", 0));
    BOOST_TEST(token_fails_at<Tree>("True", 0));
    BOOST_TEST(token_fails_at<Tree>("truer", 4));
    BOOST_TEST(token_fails_at<Tree>("fals", 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(dates_and_times_keep_their_exact_token, Tree, documents) {
    for (auto const token :
         {"1979-05-27T07:32:00Z"sv, "1979-05-27T00:32:00-07:00"sv,
          "1979-05-27T00:32:00.999999+07:00"sv, "1979-05-27 07:32:00Z"sv, "1979-05-27t07:32:00z"sv,
          "1979-05-27T07:32:00"sv, "1979-05-27 00:32:00.999999"sv, "1979-05-27"sv, "07:32:00"sv,
          "00:32:00.123456789"sv, "23:59:60"sv, "2000-02-29"sv,
          "1987-07-05T17:45:56.1234567890123Z"sv}) {
        if (!token.empty()) {
            BOOST_TEST(token_reads_as_itself<Tree>(token), token);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_date_followed_by_a_space_and_no_time_is_a_date, Tree, documents) {
    BOOST_TEST(reads_as("d = 1979-05-27 # birthday\na = [1979-05-27 ]\n",
                        bq::make_tree<Tree>({{"d", "1979-05-27"}, {"a", {{"", "1979-05-27"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_dates_and_times_are_syntax_at_the_wrong_field, Tree,
                              documents) {
    BOOST_TEST(token_fails_at<Tree>("1979-13-01", 5));
    BOOST_TEST(token_fails_at<Tree>("1979-00-01", 5));
    BOOST_TEST(token_fails_at<Tree>("1979-01-32", 8));
    BOOST_TEST(token_fails_at<Tree>("1979-01-00", 8));
    BOOST_TEST(token_fails_at<Tree>("1979-04-31", 8));
    BOOST_TEST(token_fails_at<Tree>("1900-02-29", 8));
    BOOST_TEST(token_fails_at<Tree>("2023-02-29", 8));
    BOOST_TEST(token_fails_at<Tree>("24:00:00", 0));
    BOOST_TEST(token_fails_at<Tree>("23:60:00", 3));
    BOOST_TEST(token_fails_at<Tree>("23:59:61", 6));
    BOOST_TEST(token_fails_at<Tree>("07:32:00.", 9));
    BOOST_TEST(token_fails_at<Tree>("7:32:00", 1));
    BOOST_TEST(token_fails_at<Tree>("1979-5-27", 6));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27X07:32:00", 10));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27T07:32:00+24:00", 20));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27T07:32:00+07:60", 23));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27T07:32:00+0700", 22));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27T07:32:00ZZ", 20));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27T", 11));
    BOOST_TEST(token_fails_at<Tree>("1979-05-27 07:32:00 Z", 20));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(arrays_are_entries_with_empty_keys, Tree, documents) {
    BOOST_TEST(
        reads_as("list = [\n  \"x\", # first\n\n  [ \"y\", 'z' ],\n  {},\n]\n"
                 "flat = [\"a\",\"b\"]\n",
                 bq::make_tree<Tree>({
                     {"list",
                      {{bq::append(""sv), "x"},
                       {bq::append(""sv), {{bq::append(""sv), "y"}, {bq::append(""sv), "z"}}},
                       {bq::append(""sv)}}},
                     {"flat", {{bq::append(""sv), "a"}, {bq::append(""sv), "b"}}},
                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(inline_tables_are_mappings, Tree, documents) {
    BOOST_TEST(reads_as("point = { x = \"1\", y = { z = [\"2\"] } }\n",
                        bq::make_tree<Tree>({
                            {"point", {{"x", "1"}, {"y", {{"z", {{bq::append(""sv), "2"}}}}}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(toml_1_1_inline_tables_may_span_lines_and_end_with_a_comma, Tree,
                              documents) {
    BOOST_TEST(reads_as("point = { # start\n  x = \"1\",\n\n  y = { z = \"2\", },\n}\n"
                        "empty = {\n}\n",
                        bq::make_tree<Tree>({
                            {"point", {{"x", "1"}, {"y", {{"z", "2"}}}}},
                            {"empty"},
                        })));
    BOOST_TEST(fails_at<Tree>("a = { , }", errc::syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("a = { b = 1,, }", errc::syntax, 12, 1, 13));
    BOOST_TEST(fails_at<Tree>("a = { b\n= 1 }", errc::syntax, 7, 1, 8));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(toml_1_1_hex_and_escape_character_escapes_are_their_character, Tree,
                              documents) {
    BOOST_TEST(reads_as("\"k\\x41\" = \"\\x00\\x7f\\xE9\\e\"\nm = \"\"\"\\e[0m\\x41\"\"\"\n",
                        bq::make_tree<Tree>({
                            {"kA", "\0\x7f\xC3\xA9\x1B"sv},
                            {"m", "\x1B[0mA"},
                        })));
    BOOST_TEST(fails_at<Tree>("a = \"\\x4\"", errc::syntax, 8, 1, 9));
    BOOST_TEST(fails_at<Tree>("a = \"\\xG0\"", errc::syntax, 7, 1, 8));
    BOOST_TEST(fails_at<Tree>("a = \"\\x4", errc::unexpected_end, 8, 1, 9));
    BOOST_TEST(fails_at<Tree>("a = \"\\E\"", errc::syntax, 5, 1, 6));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(toml_1_1_times_without_seconds_keep_their_exact_token, Tree,
                              documents) {
    for (auto const token : {"07:32"sv, "1979-05-27T07:32Z"sv, "1979-05-27 07:32"sv,
                             "1979-05-27T07:32-07:00"sv, "1979-05-27t07:32"sv}) {
        BOOST_TEST(token_reads_as_itself<Tree>(token), token);
    }
    BOOST_TEST(token_fails_at<Tree>("07:32.5", 5));
    BOOST_TEST(token_fails_at<Tree>("07:3", 4));
    BOOST_TEST(token_fails_at<Tree>("07:32:", 6));
}

// Cases adapted from toml-test (https://github.com/toml-lang/toml-test), tests/valid/key and
// tests/valid/inline-table. MIT License. Copyright (c) 2018 TOML authors.
BOOST_AUTO_TEST_CASE_TEMPLATE(dotted_keys_create_tables_at_the_root_in_tables_and_in_inline_tables,
                              Tree, documents) {
    BOOST_TEST(reads_as("name.first = \"Arthur\"\n\"name\".'last' = \"Dent\"\n"
                        "many . dots.dot = 42\n",
                        bq::make_tree<Tree>({
                            {"name", {{"first", "Arthur"}, {"last", "Dent"}}},
                            {"many", {{"dots", {{"dot", "42"}}}}},
                        })));
    BOOST_TEST(reads_as(
        "top.key = 1\n[tbl]\na.b.c = 42.666\n[a.few.dots]\npolka.dot = \"again?\"\n"
        "polka.dance-with = \"Dot\"\n",
        bq::make_tree<Tree>({
            {"top", {{"key", "1"}}},
            {"tbl", {{"a", {{"b", {{"c", "42.666"}}}}}}},
            {"a", {{"few", {{"dots", {{"polka", {{"dot", "again?"}, {"dance-with", "Dot"}}}}}}}}},
        })));
    BOOST_TEST(
        reads_as("''.x = \"empty.x\"\nx.\"\" = \"x.empty\"\n[a]\n\"\".'' = \"empty.empty\"\n",
                 bq::make_tree<Tree>({
                     {"", {{"x", "empty.x"}}},
                     {"x", {{"", "x.empty"}}},
                     {"a", {{"", {{"", "empty.empty"}}}}},
                 })));
    BOOST_TEST(reads_as("a = {   a.b  =  1   }\nc = {   a   .   b  =  1, a.c = 2 }\n",
                        bq::make_tree<Tree>({
                            {"a", {{"a", {{"b", "1"}}}}},
                            {"c", {{"a", {{"b", "1"}, {"c", "2"}}}}},
                        })));
}

// Cases adapted from toml-test (https://github.com/toml-lang/toml-test), tests/valid/table and
// tests/valid/array. MIT License. Copyright (c) 2018 TOML authors.
BOOST_AUTO_TEST_CASE_TEMPLATE(arrays_of_tables_are_sequences_of_tables_in_file_order, Tree,
                              documents) {
    BOOST_TEST(reads_as("[[a]]\nx = 1\n[[b]]\n[[a]]\n[[ \"a\" ]]\ny = 2\n",
                        bq::make_tree<Tree>({
                            {"a",
                             {{bq::append(""sv), {{"x", "1"}}},
                              {bq::append(""sv)},
                              {bq::append(""sv), {{"y", "2"}}}}},
                            {"b", {{bq::append(""sv)}}},
                        })));
    BOOST_TEST(reads_as("[[a]]\n    [[a.b]]\n        [a.b.c]\n            d = \"val0\"\n"
                        "    [[a.b]]\n        [a.b.c]\n            d = \"val1\"\n",
                        bq::make_tree<Tree>({
                            {"a",
                             {{bq::append(""sv),
                               {{"b",
                                 {{bq::append(""sv), {{"c", {{"d", "val0"}}}}},
                                  {bq::append(""sv), {{"c", {{"d", "val1"}}}}}}}}}}},
                        })));
    BOOST_TEST(reads_as("[[a.b]]\nx = 1\n\n[a]\ny = 2\n",
                        bq::make_tree<Tree>({
                            {"a", {{"b", {{bq::append(""sv), {{"x", "1"}}}}}, {"y", "2"}}},
                        })));
    BOOST_TEST(reads_as(
        "[fruit]\napple.color = \"red\"\n\n[[fruit.apple.seeds]]\nsize = 2\n",
        bq::make_tree<Tree>({
            {"fruit",
             {{"apple", {{"color", "red"}, {"seeds", {{bq::append(""sv), {{"size", "2"}}}}}}}}},
        })));
    BOOST_TEST(reads_as("top.key = 1\n[[arr]]\na.b.c=1\na.b.d=2\n[[arr]]\na.b.c=3\n",
                        bq::make_tree<Tree>({
                            {"top", {{"key", "1"}}},
                            {"arr",
                             {{bq::append(""sv), {{"a", {{"b", {{"c", "1"}, {"d", "2"}}}}}}},
                              {bq::append(""sv), {{"a", {{"b", {{"c", "3"}}}}}}}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_items_array_of_tables_is_a_sequence_root, Tree, documents) {
    BOOST_TEST(reads_as("[[\"$items\"]]\nk = \"1\"\n[[\"$items\"]]\nk = \"2\"\n",
                        bq::make_tree<Tree>({
                            {bq::append(""sv), {{"k", "1"}}},
                            {bq::append(""sv), {{"k", "2"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_strings_tables_and_arrays_are_empty_entries, Tree, documents) {
    BOOST_TEST(reads_as("s = \"\"\nt = {}\nu = []\n[v]\n",
                        bq::make_tree<Tree>({{"s"}, {"t"}, {"u"}, {"v"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(markers_that_fit_their_form_become_payloads_and_sequences, Tree,
                              documents) {
    BOOST_TEST(
        reads_as("\"$\" = \"p\"\nk = \"v\"\n", bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}})));
    BOOST_TEST(reads_as("\"$items\" = [\"a\", \"b\"]\n",
                        bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}})));
    BOOST_TEST(reads_as("\"$\" = \"p\"\n\"$key\" = \"k\"\n\"$items\" = [\"a\", \"b\"]\n",
                        bq::make_tree<Tree>({
                            {bq::self, "p"},
                            {bq::append("k"sv), "a"},
                            {bq::append("k"sv), "b"},
                        })));
    BOOST_TEST(reads_as("\"$pairs\" = [{a = \"1\"}, {b = \"2\"}, {a = \"3\"}]\n",
                        bq::make_tree<Tree>({
                            {bq::append("a"sv), "1"},
                            {bq::append("b"sv), "2"},
                            {bq::append("a"sv), "3"},
                        })));
    BOOST_TEST(reads_as("[a]\n[b]\n[a.c]\n\"$\" = \"p\"\n",
                        bq::make_tree<Tree>({{"a", {{"c", "p"}}}, {"b"}})));
    BOOST_TEST(reads_as("x = { \"$items\" = [{ \"$\" = \"p\" }, \"q\"] }\n",
                        bq::make_tree<Tree>({
                            {"x", {{bq::append(""sv), "p"}, {bq::append(""sv), "q"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_token_fits_as_a_marker_value_like_a_string, Tree, documents) {
    BOOST_TEST(reads_as("\"$\" = 1\n", bq::make_tree<Tree>({{bq::self, "1"}})));
    BOOST_TEST(reads_as("\"$\" = 2024-01-02T03:04:05Z\nk = \"v\"\n",
                        bq::make_tree<Tree>({{bq::self, "2024-01-02T03:04:05Z"}, {"k", "v"}})));
    BOOST_TEST(reads_as("\"$key\" = 7\n\"$items\" = [true]\n",
                        bq::make_tree<Tree>({{bq::append("7"sv), "true"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_candidate_that_does_not_fit_stays_a_key, Tree, documents) {
    BOOST_TEST(reads_as("\"$schema\" = \"s\"\n", bq::make_tree<Tree>({{"$schema", "s"}})));
    BOOST_TEST(reads_as("\"$\" = \"p\"\n\"$items\" = \"a\"\n",
                        bq::make_tree<Tree>({{bq::self, "p"}, {"$items", "a"}})));
    BOOST_TEST(reads_as("[\"$\"]\nk = \"v\"\n", bq::make_tree<Tree>({{"$", {{"k", "v"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_table_is_a_binary_payload_and_a_b64_name_a_binary_key, Tree,
                              documents) {
    BOOST_TEST(reads_as("b = { \"$b64\" = \"/w\" }\n", bq::make_tree<Tree>({{"b", "\xFF"}})));
    BOOST_TEST(reads_as("[b]\n\"$b64\" = '''\nAQEB\nAQ'''\n",
                        bq::make_tree<Tree>({{"b", "\x01\x01\x01\x01"}})));
    BOOST_TEST(reads_as("\"$\" = { \"$b64\" = \"/w\" }\nk = \"v\"\n",
                        bq::make_tree<Tree>({{bq::self, "\xFF"}, {"k", "v"}})));
    BOOST_TEST(reads_as("\"$b64:/g\" = \"v\"\n[\"$b64:/Q\".\"$b64:/A\"]\nk = \"w\"\n",
                        bq::make_tree<Tree>({{"\xFE", "v"}, {"\xFD", {{"\xFC", {{"k", "w"}}}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_b64_candidate_that_does_not_fit_stays_a_key, Tree, documents) {
    BOOST_TEST(reads_as("\"$b64\" = \"!\"\n", bq::make_tree<Tree>({{"$b64", "!"}})));
    BOOST_TEST(reads_as("\"$b64\" = 1\n", bq::make_tree<Tree>({{"$b64", "1"}})));
    BOOST_TEST(reads_as("\"$b64\" = \"/w\"\nk = \"v\"\n",
                        bq::make_tree<Tree>({{"$b64", "/w"}, {"k", "v"}})));
    BOOST_TEST(reads_as("\"$b64:\" = \"v\"\n\"$b64:!\" = \"w\"\n",
                        bq::make_tree<Tree>({{"$b64:", "v"}, {"$b64:!", "w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_doubled_dollar_is_removed_once, Tree, documents) {
    BOOST_TEST(reads_as("\"$$x\" = \"1\"\n\"$$\" = \"2\"\n\"$$$items\" = \"3\"\n",
                        bq::make_tree<Tree>({{"$x", "1"}, {"$", "2"}, {"$$items", "3"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_defined_twice_is_a_redefinition, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a = 1\na = 2\n", errc::redefinition, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("a = { b = 1, b = 2 }", errc::redefinition, 13, 1, 14));
    BOOST_TEST(fails_at<Tree>("[t]\na = 1\n'a' = 2\n", errc::redefinition, 10, 3, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_equal_after_escape_removal_are_a_redefinition, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("\"$x\" = \"1\"\n\"$$x\" = \"2\"\n", errc::redefinition, 11, 2, 1));
    BOOST_TEST(fails_at<Tree>("\"$\" = \"1\"\n\"$$\" = \"2\"\n", errc::redefinition, 10, 2, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_cannot_redefine_a_table_or_a_value, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("[a]\n[a]\n", errc::redefinition, 4, 2, 1));
    BOOST_TEST(fails_at<Tree>("[a.b]\n[a]\n[a.b]\n", errc::redefinition, 10, 3, 1));
    BOOST_TEST(fails_at<Tree>("a = 1\n[a.b]\n", errc::redefinition, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("a = {}\n[a]\n", errc::redefinition, 7, 2, 1));
    BOOST_TEST(fails_at<Tree>("a = []\n[a.b]\n", errc::redefinition, 7, 2, 1));
    BOOST_TEST(fails_at<Tree>("[a]\nb = 1\n[a.b]\n", errc::redefinition, 10, 3, 1));
}

// Cases adapted from toml-test (https://github.com/toml-lang/toml-test), tests/invalid/table,
// tests/invalid/key, tests/invalid/inline-table and tests/invalid/array. MIT License. Copyright
// (c) 2018 TOML authors.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_dotted_key_cannot_redefine_a_value_or_enter_a_closed_table, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("a = false\na.b = true\n", errc::redefinition, 10, 2, 1));
    BOOST_TEST(fails_at<Tree>("a.b = 1\na.b.c = 2\n", errc::redefinition, 8, 2, 1));
    BOOST_TEST(fails_at<Tree>("a.b.c = 1\na.b = 2\n", errc::redefinition, 10, 2, 1));
    BOOST_TEST(fails_at<Tree>("a.b=0\na={}\n", errc::redefinition, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("a = { b = 1 }\na.b = 2\n", errc::redefinition, 14, 2, 1));
    BOOST_TEST(fails_at<Tree>("a = {b.a = 1, b = 2, b.c = 3}", errc::redefinition, 14, 1, 15));
    BOOST_TEST(fails_at<Tree>("tab = { inner = { dog = \"best\" }, inner.cat = \"worst\" }",
                              errc::redefinition, 34, 1, 35));
    BOOST_TEST(
        fails_at<Tree>("[a.b.c]\n  z = 9\n\n[a]\n  b.c.t = \"x\"\n", errc::redefinition, 23, 5, 3));
    BOOST_TEST(fails_at<Tree>("[[a.b]]\n\n[a]\nb.y = 2\n", errc::redefinition, 13, 4, 1));
    BOOST_TEST(fails_at<Tree>("[[tab.arr]]\n[tab]\narr.val1=1\n", errc::redefinition, 18, 3, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_dotted_key_may_enter_an_implicit_table_of_its_own_section, Tree,
                              documents) {
    BOOST_TEST(reads_as("[a.b.c]\nz = 9\n[a]\nb.d = 1\n",
                        bq::make_tree<Tree>({{"a", {{"b", {{"c", {{"z", "9"}}}, {"d", "1"}}}}}})));
    BOOST_TEST(fails_at<Tree>("[a.b.c]\n[a]\nb.d = 1\n[a.b]\n", errc::redefinition, 20, 4, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_cannot_redefine_a_dotted_key_table, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("[fruit]\napple.color = \"red\"\n\n[fruit.apple]\n",
                              errc::redefinition, 29, 4, 1));
    BOOST_TEST(fails_at<Tree>("[fruit]\napple.taste.sweet = true\n\n[fruit.apple.taste]\n",
                              errc::redefinition, 34, 4, 1));
    BOOST_TEST(fails_at<Tree>("[fruit]\napple.color = \"red\"\n\n[[fruit.apple]]\n",
                              errc::redefinition, 29, 4, 1));
    BOOST_TEST(
        reads_as("[fruit]\napple.color = \"red\"\n[fruit.apple.texture]\nsmooth = true\n",
                 bq::make_tree<Tree>({
                     {"fruit", {{"apple", {{"color", "red"}, {"texture", {{"smooth", "true"}}}}}}},
                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_inline_table_cannot_be_extended, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a={}\n[a.b]\n", errc::redefinition, 5, 2, 1));
    BOOST_TEST(fails_at<Tree>("inline-t = { nest = {} }\n\n[[inline-t.nest]]\n", errc::redefinition,
                              26, 3, 1));
    BOOST_TEST(
        fails_at<Tree>("[a]\nb = { c = 2, d = {} }\n[a.b]\nc = 2\n", errc::redefinition, 26, 3, 1));
    BOOST_TEST(fails_at<Tree>("a = [{ b = 1 }]\n[a.c]\n", errc::redefinition, 16, 2, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_of_tables_cannot_mix_with_tables_or_static_arrays, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("[tbl]\n[[tbl]]\n", errc::redefinition, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("[[tbl]]\n[tbl]\n", errc::redefinition, 8, 2, 1));
    BOOST_TEST(fails_at<Tree>("fruit = []\n\n[[fruit]]\n", errc::redefinition, 12, 3, 1));
    BOOST_TEST(fails_at<Tree>("a=true\n[[a]]\n", errc::redefinition, 7, 2, 1));
    BOOST_TEST(fails_at<Tree>("[[albums.songs]]\nname = \"x\"\n\n[[albums]]\n", errc::redefinition,
                              29, 4, 1));
    BOOST_TEST(fails_at<Tree>("[[fruit]]\n[[fruit.variety]]\n[fruit.variety]\n", errc::redefinition,
                              28, 3, 1));
    BOOST_TEST(fails_at<Tree>("[[parent-table.arr]]\n[parent-table]\nnot-arr = 1\narr = 2\n",
                              errc::redefinition, 48, 4, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(header_brackets_and_keys_must_be_well_formed, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("[ [table]]", errc::syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("[[table] ]", errc::syntax, 8, 1, 9));
    BOOST_TEST(fails_at<Tree>("[[]]", errc::syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("[naughty..naughty]", errc::syntax, 9, 1, 10));
    BOOST_TEST(fails_at<Tree>("a. = 1", errc::syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("a..b = 1", errc::syntax, 2, 1, 3));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_byte_order_mark_is_skipped_only_in_utf8, Tree, documents) {
    BOOST_TEST(reads_as("\xEF\xBB\xBF"
                        "a = \"b\"\n",
                        bq::make_tree<Tree>({{"a", "b"}})));
    BOOST_TEST(fails_at<Tree>("\xFF\xFE"
                              "a\0"sv,
                              errc::invalid_text, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("\xFE\xFF\0a"sv, errc::invalid_text, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("\xEF\xBB\xBF"
                              "a = \"b\"\n\xEF\xBB\xBF",
                              errc::syntax, 11, 2, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ill_formed_utf8_anywhere_is_invalid_text, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a = \"\xC3\x28\"", errc::invalid_text, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = '\xED\xA0\x80'", errc::invalid_text, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("# \xFF\na = 1", errc::invalid_text, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("\xFF = 1", errc::invalid_text, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("a = \"\\uD800\"", errc::invalid_text, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = \"\\U00110000\"", errc::invalid_text, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = = \xFF", errc::invalid_text, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("[a]]\nb = \xC3", errc::invalid_text, 9, 2, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(grammar_errors_are_syntax_with_their_position, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a = 1 b", errc::syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("[a\n", errc::syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("a = \"x\ny\"", errc::syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("a = \"\\q\"", errc::syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = \"\x01\"", errc::syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = 1\rb = 2", errc::syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = \"\"\"x\"\"\"\"\"\"", errc::syntax, 13, 1, 14));
    BOOST_TEST(fails_at<Tree>("a = { b = 1 c = 2 }", errc::syntax, 12, 1, 13));
    BOOST_TEST(fails_at<Tree>("a = [\"x\" \"y\"]", errc::syntax, 9, 1, 10));
    BOOST_TEST(fails_at<Tree>("= 1", errc::syntax, 0, 1, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(input_that_ends_inside_a_construct_is_an_unexpected_end, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("a = \"abc", errc::unexpected_end, 8, 1, 9));
    BOOST_TEST(fails_at<Tree>("a =", errc::unexpected_end, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("a", errc::unexpected_end, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("[a", errc::unexpected_end, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("a = [\n\"x\",\n", errc::unexpected_end, 11, 3, 1));
    BOOST_TEST(fails_at<Tree>("a = {", errc::unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a = '''x''", errc::unexpected_end, 10, 1, 11));
    BOOST_TEST(fails_at<Tree>("a = \"\\u00", errc::unexpected_end, 9, 1, 10));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_entry_limit_counts_every_entry_and_implicit_tables, Tree,
                              documents) {
    BOOST_TEST(bq::toml.read<Tree>("a = [\"x\", \"y\"]"sv, {.max_entries = 4}).has_value());
    BOOST_TEST(
        fails_at<Tree>("a = [\"x\", \"y\"]", errc::entry_limit, 10, 1, 11, {.max_entries = 3}));
    BOOST_TEST(bq::toml.read<Tree>("[a.b]"sv, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>("[a.b]", errc::entry_limit, 3, 1, 4, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>("a = { b = 1 }", errc::entry_limit, 6, 1, 7, {.max_entries = 2}));
    BOOST_TEST(bq::toml.read<Tree>("[[a]]\n[[a]]"sv, {.max_entries = 4}).has_value());
    BOOST_TEST(fails_at<Tree>("[[a]]\n[[a]]", errc::entry_limit, 8, 2, 3, {.max_entries = 3}));
    BOOST_TEST(bq::toml.read<Tree>("a.b = 1"sv, {.max_entries = 3}).has_value());
    BOOST_TEST(fails_at<Tree>("a.b = 1", errc::entry_limit, 0, 1, 1, {.max_entries = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_counts_tables_and_arrays, Tree, documents) {
    BOOST_TEST(bq::toml.read<Tree>("a = [[]]"sv, {.max_depth = 3}).has_value());
    BOOST_TEST(fails_at<Tree>("a = [[]]", errc::depth_limit, 5, 1, 6, {.max_depth = 2}));
    BOOST_TEST(bq::toml.read<Tree>("[a.b]\n[c]"sv, {.max_depth = 3}).has_value());
    BOOST_TEST(fails_at<Tree>("[a.b]", errc::depth_limit, 3, 1, 4, {.max_depth = 2}));
    BOOST_TEST(fails_at<Tree>("[a]\nb = {}", errc::depth_limit, 8, 2, 5, {.max_depth = 2}));
    BOOST_TEST(bq::toml.read<Tree>("a = \"x\""sv, {.max_depth = 1}).has_value());
    BOOST_TEST(bq::toml.read<Tree>("[[a]]\n[a.b]"sv, {.max_depth = 4}).has_value());
    BOOST_TEST(fails_at<Tree>("[[a]]\n[a.b]", errc::depth_limit, 9, 2, 4, {.max_depth = 3}));
    BOOST_TEST(fails_at<Tree>("[[a]]", errc::depth_limit, 2, 1, 3, {.max_depth = 2}));
    BOOST_TEST(bq::toml.read<Tree>("a.b.c = []"sv, {.max_depth = 4}).has_value());
    BOOST_TEST(fails_at<Tree>("a.b.c = []", errc::depth_limit, 8, 1, 9, {.max_depth = 3}));
    BOOST_TEST(fails_at<Tree>("a.b.c = 1", errc::depth_limit, 2, 1, 3, {.max_depth = 2}));
}

BOOST_AUTO_TEST_CASE(input_is_any_contiguous_range_of_characters) {
    auto const expected = bq::make_doc({{"a", "1"}});
    BOOST_TEST((bq::toml.read("a = 1") == expected));
    BOOST_TEST((bq::toml.read(std::string("a = 1")) == expected));
    std::string const text = "a = 1";
    BOOST_TEST((bq::toml.read(std::span<char const>(text)) == expected));
    BOOST_TEST((bq::toml.read(text, bq::profile::native) == expected));
    BOOST_TEST((bq::toml.read(text, bq::profile::native, {.max_entries = 2}) == expected));
}

BOOST_AUTO_TEST_CASE(a_character_array_loses_only_a_trailing_nul) {
    char const unterminated[] = {'a', '=', '1'};
    BOOST_TEST((bq::toml.read(unterminated) == bq::make_doc({{"a", "1"}})));
    char const padded[] = "a = 1\0#";
    BOOST_TEST((bq::toml.read(padded).error().offset == 5u));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text = "[\"a key too long for the small string buffer\"]\n"
                      "list = [\"a payload too long for the inline buffer\"]\n"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::optional<bq::test::pmr_doc> result;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    result = bq::toml.read<bq::test::pmr_doc>(text, {}, allocator).value();
    BOOST_TEST((bq::toml.read<bq::test::pmr_doc>(text, allocator).value() == *result));
    BOOST_TEST((bq::toml.read<bq::test::pmr_doc>(text, bq::profile::native, allocator).value() ==
                *result));
    BOOST_TEST(
        (bq::toml.read<bq::test::pmr_doc>(text, bq::profile::native, {}, allocator).value() ==
         *result));
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [key, table] = *result->children().begin();
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(table.get_allocator().resource() == &arena);
    BOOST_TEST((*result ==
                bq::make_tree<bq::test::pmr_doc>({
                    {"a key too long for the small string buffer",
                     {{"list", {{bq::append(""sv), "a payload too long for the inline buffer"}}}}},
                })));
}

BOOST_AUTO_TEST_SUITE_END()
