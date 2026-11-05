#include <bq/doc.hpp>
#include <bq/format/json/read.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;
using namespace bq::test;

template <class Tree>
struct json5_case {
    std::string_view text;
    Tree expected;
};

template <class Tree>
Tree payload(std::string_view text) {
    return bq::make_tree<Tree>({{bq::self, text}});
}

// Cases adapted from json5-tests (https://github.com/json5/json5-tests).
// MIT License. Copyright (c) 2012-2018 Aseem Kishore, and others.
template <class Tree>
std::vector<json5_case<Tree>> json5_tests() {
    return {
        {"[\n    null,\n]", bq::make_tree<Tree>({{bq::append(""sv)}})},
        {"{\n    \"foo\": \"bar\",\n}", bq::make_tree<Tree>({{"foo", "bar"}})},
        {"[\n    false\n    /*\n        true\n    */\n]",
         bq::make_tree<Tree>({{bq::append(""sv), "false"}})},
        {"null\n/*\n    Some non-comment top-level value is needed;\n    we use null above.\n*/",
         Tree()},
        {"null // Some non-comment top-level value is needed; we use null here.", Tree()},
        {"// Some non-comment top-level value is needed; we use null below.\nnull", Tree()},
        {"/**\n * This is a JavaDoc-like block comment.\n * It contains asterisks inside of it.\n"
         " * It might also be closed with multiple asterisks.\n * Like this:\n **/\ntrue",
         payload<Tree>("true")},
        {"0xC8", payload<Tree>("0xC8")},
        {"0xc8", payload<Tree>("0xc8")},
        {".5", payload<Tree>(".5")},
        {"5.", payload<Tree>("5.")},
        {"+15", payload<Tree>("+15")},
        {"Infinity", payload<Tree>("Infinity")},
        {"-Infinity", payload<Tree>("-Infinity")},
        {"NaN", payload<Tree>("NaN")},
        {"'hello world'", payload<Tree>("hello world")},
        {"'hello\\\n world'", payload<Tree>("hello world")},
        {"{\n    'hello': \"world\"\n}", bq::make_tree<Tree>({{"hello", "world"}})},
        {"{\n    hello: \"world\",\n    _: \"underscore\",\n    $: \"dollar sign\",\n"
         "    one1: \"numerals\",\n    _$_: \"multiple symbols\",\n"
         "    $_$hello123world_$_: \"mixed\"\n}",
         bq::make_tree<Tree>({
             {bq::self, "dollar sign"},
             {"hello", "world"},
             {"_", "underscore"},
             {"one1", "numerals"},
             {"_$_", "multiple symbols"},
             {"$_$hello123world_$_", "mixed"},
         })},
        {"{\n    \xC3\xBCml\xC3\xA5\xC3\xBBt: \"that's not really an \xC3\xBCml\xC3\xA4\xC3\xBCt, "
         "but this is\"\n}",
         bq::make_tree<Tree>({{"\xC3\xBCml\xC3\xA5\xC3\xBBt",
                               "that's not really an \xC3\xBCml\xC3\xA4\xC3\xBCt, but this is"}})},
        {"{\n    sig\\u03A3ma: \"the sum of all things\"\n}",
         bq::make_tree<Tree>({{"sig\xCE\xA3ma", "the sum of all things"}})},
        {"{\n    \f   // An invalid form feed character (\\x0c) has been entered before this "
         "comment.\n    // Be careful not to delete it.\n  \"a\": true\n}\n",
         bq::make_tree<Tree>({{"a", "true"}})},
    };
}

} // namespace

BOOST_AUTO_TEST_SUITE(json5_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(json5_tests_cases_are_accepted, Tree, documents) {
    for (auto const& [text, expected] : json5_tests<Tree>()) {
        BOOST_TEST_CONTEXT(text) {
            BOOST_TEST(reads_as(text, expected));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(comments_are_white_space, Tree, documents) {
    auto const ab = bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}});
    BOOST_TEST(reads_as("// c\n['a', 'b']", ab));
    BOOST_TEST(reads_as("['a'/* c */,/**/'b'/***/]", ab));
    BOOST_TEST(reads_as("[// c\r'a',// c\xE2\x80\xA8'b'// c\xE2\x80\xA9]", ab));
    BOOST_TEST(reads_as("['a',// c\xE2\x80\xA7\xE2\x80\n'b']", ab));
    BOOST_TEST(reads_as("/* a\n * b **/\"a\" // after the root", payload<Tree>("a")));
    BOOST_TEST(reads_as("\"a\" /* after the root */", payload<Tree>("a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unterminated_comment_is_an_unexpected_end, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("[1,\n /* open", unexpected_end, 12, 2, 9));
    BOOST_TEST(fails_at<Tree>("[1 /* open *", unexpected_end, 12, 1, 13));
    BOOST_TEST(fails_at<Tree>("\"a\" /", unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("\"a\" /x", syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("// only a comment", unexpected_end, 17, 1, 18));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(trailing_commas_end_objects_and_arrays, Tree, documents) {
    BOOST_TEST(reads_as("['a',]", bq::make_tree<Tree>({{bq::append(""sv), "a"}})));
    BOOST_TEST(reads_as("{a: '1', b: '2', }", bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}})));
    BOOST_TEST(fails_at<Tree>("[,]", syntax, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("['a',,]", syntax, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("{,}", syntax, 1, 1, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(single_quoted_strings_and_names, Tree, documents) {
    BOOST_TEST(reads_as(R"('a"b')", payload<Tree>("a\"b")));
    BOOST_TEST(reads_as(R"('a\'b')", payload<Tree>("a'b")));
    BOOST_TEST(reads_as(R"("a'b")", payload<Tree>("a'b")));
    BOOST_TEST(reads_as(R"({'k': 'v', "q": 'w'})", bq::make_tree<Tree>({{"k", "v"}, {"q", "w"}})));
    BOOST_TEST(fails_at<Tree>("'abc", unexpected_end, 4, 1, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(unquoted_names_take_ascii_identifier_bytes_and_bytes_from_0x80, Tree,
                              documents) {
    BOOST_TEST(
        reads_as("{a: '1', $_a1: '2', _: '3', true: '4', Infinity: '5'}", bq::make_tree<Tree>({
                                                                              {"a", "1"},
                                                                              {"$_a1", "2"},
                                                                              {"_", "3"},
                                                                              {"true", "4"},
                                                                              {"Infinity", "5"},
                                                                          })));
    BOOST_TEST(
        reads_as("{\xC3\xA9t\xC3\xA9: '1'}", bq::make_tree<Tree>({{"\xC3\xA9t\xC3\xA9", "1"}})));
    BOOST_TEST(reads_as("{\xFF\x80: '1'}", bq::make_tree<Tree>({{"\xFF\x80", "1"}})));
    BOOST_TEST(reads_as("{a\xE2\x82\xAC"
                        "b: '1'}",
                        bq::make_tree<Tree>({{"a\xE2\x82\xAC"
                                              "b",
                                              "1"}})));
    BOOST_TEST(reads_as("{\xE2\x82\xAC: '1'}", bq::make_tree<Tree>({{"\xE2\x82\xAC", "1"}})));
    BOOST_TEST(reads_as("{a\xE2\x80: '1'}", bq::make_tree<Tree>({{"a\xE2\x80", "1"}})));
    BOOST_TEST(reads_as("{\xE2\x80\xA7: '1'}", bq::make_tree<Tree>({{"\xE2\x80\xA7", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(json5_white_space_ends_an_unquoted_name, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({{"a", "1"}});
    BOOST_TEST(reads_as("{a\xE2\x80\x83: '1'}", expected));
    BOOST_TEST(reads_as("{a\xC2\xA0: '1'}", expected));
    BOOST_TEST(reads_as("{\xEF\xBB\xBF"
                        "a\xEF\xBB\xBF: '1'}",
                        expected));
    BOOST_TEST(reads_as("{a/* c */: '1'}", expected));
    BOOST_TEST(reads_as("{\n\ta\n:\n'1'\n}", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(unicode_escapes_in_unquoted_names_are_decoded, Tree, documents) {
    BOOST_TEST(reads_as(R"({a\u0062: '1'})", bq::make_tree<Tree>({{"ab", "1"}})));
    BOOST_TEST(reads_as(R"({\u0031: '1'})", bq::make_tree<Tree>({{"1", "1"}})));
    BOOST_TEST(reads_as(R"({a\u003Ab: '1'})", bq::make_tree<Tree>({{"a:b", "1"}})));
    BOOST_TEST(
        reads_as(R"({\uD83D\uDE00: '1'})", bq::make_tree<Tree>({{"\xF0\x9F\x98\x80", "1"}})));
    BOOST_TEST(reads_as(R"({\uD83D: '1'})", bq::make_tree<Tree>({{"\xED\xA0\xBD", "1"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bad_unquoted_name_is_a_syntax_error, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("{1a: '1'}", syntax, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("{a-b: '1'}", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>(R"({a\x62: '1'})", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>(R"({a\u00G2: '1'})", syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("{a b: '1'}", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("{a\xE2\x80}", syntax, 4, 1, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(json5_numbers_are_stored_exactly_as_written, Tree, documents) {
    std::vector<std::string_view> const numbers = {
        "0x1F", "0XaB",     "-0x1",      "+0x1",      ".5",  "5.",   "+1",   "+.5", "-.5e3",
        "5.e3", "Infinity", "-Infinity", "+Infinity", "NaN", "-NaN", "+NaN", "-0",  "1E+2",
    };
    for (auto const number : numbers) {
        BOOST_TEST_CONTEXT(number) {
            BOOST_TEST(reads_as(number, payload<Tree>(number)));
            auto const in_array = "[" + std::string(number) + "]";
            BOOST_TEST(reads_as(in_array, bq::make_tree<Tree>({{bq::append(""sv), number}})));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bad_json5_number_is_an_error_at_its_first_bad_byte, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("0x", unexpected_end, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("0xG", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>(".", unexpected_end, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>(".e1", syntax, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("+", unexpected_end, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("Inf", unexpected_end, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("infinity", syntax, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("NaNa", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("00", syntax, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("1.5.", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("0x1.5", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("[1a]", syntax, 2, 1, 3));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(json5_escapes_are_decoded, Tree, documents) {
    BOOST_TEST(reads_as(R"('\v\0\x41\xe9\xFF')", payload<Tree>("\v\0A\xC3\xA9\xC3\xBF"sv)));
    BOOST_TEST(reads_as(R"('\a\C\/\D\'\"')", payload<Tree>("aC/D'\"")));
    BOOST_TEST(reads_as("'\\\xC3\xA9'", payload<Tree>("\xC3\xA9")));
    BOOST_TEST(reads_as("'\\\xE2\x82\xAC'", payload<Tree>("\xE2\x82\xAC")));
    BOOST_TEST(reads_as("'\\\xE2\x80\xA7'", payload<Tree>("\xE2\x80\xA7")));
    BOOST_TEST(reads_as(R"("\uD83D\x41")", payload<Tree>("\xED\xA0\xBD"
                                                         "A")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_backslash_before_a_line_terminator_continues_the_line, Tree,
                              documents) {
    auto const expected = payload<Tree>("ab");
    BOOST_TEST(reads_as("'a\\\nb'", expected));
    BOOST_TEST(reads_as("'a\\\r\nb'", expected));
    BOOST_TEST(reads_as("'a\\\rb'", expected));
    BOOST_TEST(reads_as("'a\\\xE2\x80\xA8"
                        "b'",
                        expected));
    BOOST_TEST(reads_as("'a\\\xE2\x80\xA9"
                        "b'",
                        expected));
    BOOST_TEST(reads_as("'a\\\n\\\nb'", expected));
    BOOST_TEST(reads_as("'\\uD83D\\\n\\uDE00'", payload<Tree>("\xF0\x9F\x98\x80")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bad_json5_escape_is_a_syntax_error, Tree, documents) {
    BOOST_TEST(fails_at<Tree>(R"('\01')", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>(R"('\1')", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>(R"('\9')", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>(R"('\x4')", syntax, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>(R"('\xG1')", syntax, 3, 1, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(raw_controls_and_line_separators_are_string_content, Tree,
                              documents) {
    BOOST_TEST(reads_as("\"a\x01\tb\x7F\x00\""sv, payload<Tree>("a\x01\tb\x7F\x00"sv)));
    BOOST_TEST(reads_as("'a\xE2\x80\xA8"
                        "b\xE2\x80\xA9'",
                        payload<Tree>("a\xE2\x80\xA8"
                                      "b\xE2\x80\xA9")));
    BOOST_TEST(fails_at<Tree>("'a\nb'", syntax, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("\"a\rb\"", syntax, 2, 1, 3));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(json5_white_space_separates_tokens, Tree, documents) {
    auto const spaces = "\v\f\xC2\xA0\xEF\xBB\xBF\xE2\x80\xA8\xE2\x80\xA9\xE2\x80\x80\xE2\x80\x8A"
                        "\xE2\x80\xAF\xE2\x81\x9F\xE3\x80\x80\xE1\x9A\x80"sv;
    auto const text = std::string(spaces) + "[" + std::string(spaces) + "'a'" +
                      std::string(spaces) + "]" + std::string(spaces);
    BOOST_TEST(reads_as(text, bq::make_tree<Tree>({{bq::append(""sv), "a"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_that_only_start_json5_white_space_are_a_syntax_error, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("[\xE2\x80\x41]", syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("['a' \xE2\x82]", syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("['a' \xC2", unexpected_end, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("\xC3\xA9", syntax, 0, 1, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(markers_and_escapes_apply_to_the_decoded_name, Tree, documents) {
    BOOST_TEST(reads_as("{$b64: 'AAE'}", payload<Tree>("\x00\x01"sv)));
    BOOST_TEST(reads_as("{'$b64': 'AAE'}", payload<Tree>("\x00\x01"sv)));
    BOOST_TEST(reads_as(R"({\u0024: 'v'})", payload<Tree>("v")));
    BOOST_TEST(reads_as("{$$x: '1', $: 'p'}", bq::make_tree<Tree>({{bq::self, "p"}, {"$x", "1"}})));
    BOOST_TEST(reads_as("{'$b64:AQ': 'v'}", bq::make_tree<Tree>({{"\x01", "v"}})));
    BOOST_TEST(reads_as("{$env: {$tree: 'v'}}", bq::make_tree<Tree>({{"$env", {{"$tree", "v"}}}})));
    BOOST_TEST(reads_as("{$schema: 'x'}", bq::make_tree<Tree>({{"$schema", "x"}})));
    BOOST_TEST(reads_as("{$pairs: [{a: '1'}, {b: '2'}, {a: '3'},],}",
                        bq::make_tree<Tree>(
                            {{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}})));
    BOOST_TEST(reads_as("{$items: ['1', '2',], $key: 'k',}",
                        bq::make_tree<Tree>({{bq::append("k"sv), "1"}, {bq::append("k"sv), "2"}})));
}

BOOST_AUTO_TEST_SUITE_END()
