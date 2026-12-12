#include <bq/doc.hpp>
#include <bq/format.hpp>
#include <bq/format/json.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "json_support.hpp"
#include "unreadable_payloads.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>

namespace {

namespace json = bq::format::json;

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::documents;

constexpr auto native = bq::profile::native;
constexpr auto interop = bq::profile::interop;

template <class Profile, class Tree>
std::expected<std::string, json::write_error> write_text(Tree const& tree, Profile profile,
                                                         json::write_options const& options) {
    std::string text;
    auto const result = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile,
        options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

// Writes the Document and checks that the reader reads the same Document back.
template <class Profile, class Tree>
std::string round_trip(Tree const& tree, Profile profile, json::write_options const& options) {
    auto const text = write_text(tree, profile, options);
    BOOST_TEST_REQUIRE(text.has_value());
    auto const back = bq::json.read<Tree>(*text, profile);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *text);
    return *text;
}

template <class Tree>
std::string both_profiles(Tree const& native_tree, Tree const& interop_tree,
                          json::write_options const& options) {
    auto const native_text = round_trip(native_tree, native, options);
    auto const interop_text = round_trip(interop_tree, interop, options);
    BOOST_TEST(native_text == interop_text);
    return native_text;
}

template <class Tree>
std::string both_profiles(Tree const& tree, json::write_options const& options) {
    return both_profiles(tree, tree, options);
}

bool is_ascii(std::string_view text) {
    return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

template <class Profile, class Tree>
std::string ascii_round_trip(Tree const& tree, Profile profile) {
    auto const text = round_trip(tree, profile, {.ascii = true});
    BOOST_TEST(is_ascii(text), "not ASCII: " << text);
    return text;
}

template <class Tree>
Tree leaf(std::string_view text) {
    return bq::make_tree<Tree>({{bq::self, std::string(text)}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(json_options)

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_chooses_text_or_binary_in_native, Tree, documents) {
    BOOST_TEST(round_trip(leaf<Tree>("abc"), native, {.text_limit = 3}) == R"("abc")");
    BOOST_TEST(round_trip(leaf<Tree>("abc"), native, {.text_limit = 2}) == R"({"$b64":"YWJj"})");
    auto const large = std::string(20000, '#');
    BOOST_TEST(round_trip(leaf<Tree>(large), native, {.text_limit = 0}) == '"' + large + '"');
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_has_no_effect_in_interop, Tree, documents) {
    BOOST_TEST(round_trip(leaf<Tree>("abc"), interop, {.text_limit = 1}) == R"("abc")");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(final_newline_ends_the_output_with_one_line_ending, Tree, documents) {
    auto const object = bq::make_tree<Tree>({{"a", "b"}});
    BOOST_TEST(both_profiles(object, {}) == R"({"a":"b"})");
    BOOST_TEST(both_profiles(object, {.final_newline = true}) == "{\"a\":\"b\"}\n");
    BOOST_TEST(both_profiles(object, {.indent = 2, .final_newline = true}) ==
               "{\n  \"a\": \"b\"\n}\n");
    BOOST_TEST(both_profiles(leaf<Tree>("x"), {.final_newline = true}) == "\"x\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_ending_crlf_ends_every_line_with_crlf, Tree, documents) {
    constexpr auto crlf = bq::format::line_ending::crlf;
    auto const native_tree = bq::make_tree<Tree>({{"a", {{"", "p"}, {"", {{"b", "q"}}}}}});
    auto const interop_tree =
        bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}, {"", "p"}, {"", {{"b", "q"}}}}}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 2, .line_ending = crlf}) ==
               "{\r\n  \"a\": [\r\n    \"p\",\r\n    {\r\n      \"b\": \"q\"\r\n    }\r\n  ]\r\n}");
    BOOST_TEST(both_profiles(native_tree, interop_tree,
                             {.indent = 2, .line_ending = bq::format::line_ending::lf}) ==
               "{\n  \"a\": [\n    \"p\",\n    {\n      \"b\": \"q\"\n    }\n  ]\n}");
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.line_ending = crlf}) ==
               R"({"a":["p",{"b":"q"}]})");
    BOOST_TEST(
        both_profiles(native_tree, interop_tree, {.final_newline = true, .line_ending = crlf}) ==
        "{\"a\":[\"p\",{\"b\":\"q\"}]}\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(crlf_text_reads_back_the_same, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "l1\r\nl2\n"}});
    BOOST_TEST(both_profiles(tree, {.indent = 2,
                                    .final_newline = true,
                                    .line_ending = bq::format::line_ending::crlf}) ==
               "{\r\n  \"a\": \"l1\\r\\nl2\\n\"\r\n}\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_escapes_every_non_ascii_code_point, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"caf\xC3\xA9", "\xE2\x82\xAC \xF0\x9F\x98\x80\xEF\xBF\xBF\xF4\x8F\xBF\xBF"},
        {"k", "\xED\x9F\xBF\xEE\x80\x80"},
    });
    auto const expected =
        R"({"caf\u00e9":"\u20ac \ud83d\ude00\uffff\udbff\udfff","k":"\ud7ff\ue000"})"s;
    BOOST_TEST(ascii_round_trip(tree, native) == expected);
    BOOST_TEST(ascii_round_trip(tree, interop) == expected);
    BOOST_TEST(both_profiles(tree, {}) ==
               "{\"caf\xC3\xA9\":\"\xE2\x82\xAC \xF0\x9F\x98\x80\xEF\xBF\xBF\xF4\x8F\xBF\xBF\","
               "\"k\":\"\xED\x9F\xBF\xEE\x80\x80\"}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_escapes_an_escaped_native_key, Tree, documents) {
    BOOST_TEST(ascii_round_trip(bq::make_tree<Tree>({{"$\xC3\xA9", "v"}}), native) ==
               R"({"$$\u00e9":"v"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_keeps_lone_surrogates_as_unicode_escapes_in_interop, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"\xED\xA0\xBD", "\xED\xB8\x80\xC3\xA9\xED\xA0\xBD"},
    });
    BOOST_TEST(ascii_round_trip(tree, interop) == R"({"\ud83d":"\ude00\u00e9\ud83d"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_finds_non_ascii_at_every_place_of_an_8_byte_word, Tree,
                              documents) {
    auto const cases = bq::test::escape_placements({
        {"\xC3\xA9", "\\u00e9"},
        {"\xE2\x82\xAC", "\\u20ac"},
        {"\xF0\x9F\x98\x80", "\\ud83d\\ude00"},
        {"\"", "\\\""},
    });
    for (auto const& [text, escaped] : cases) {
        BOOST_TEST(ascii_round_trip(leaf<Tree>(text), native) == '"' + escaped + '"');
        BOOST_TEST(ascii_round_trip(leaf<Tree>(text), interop) == '"' + escaped + '"');
        BOOST_TEST(ascii_round_trip(bq::make_tree<Tree>({{text, ""}}), native) ==
                   "{\"" + escaped + "\":\"\"}");
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_writes_an_array_of_text_on_one_line_when_it_fits, Tree,
                              documents) {
    auto const native_tree = bq::make_tree<Tree>({{"a", {{"", "x"}, {"", "yz"}}}});
    auto const interop_tree =
        bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}, {"", "x"}, {"", "yz"}}}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 2, .flow_width = 11}) ==
               "{\n  \"a\": [\"x\", \"yz\"]\n}");
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 2, .flow_width = 10}) ==
               "{\n  \"a\": [\n    \"x\",\n    \"yz\"\n  ]\n}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_counts_the_written_escapes, Tree, documents) {
    auto const quote = bq::make_tree<Tree>({{"", "a\"b"}});
    auto const interop_quote = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "a\"b"}});
    BOOST_TEST(both_profiles(quote, interop_quote, {.indent = 2, .flow_width = 8}) ==
               R"(["a\"b"])");
    BOOST_TEST(both_profiles(quote, interop_quote, {.indent = 2, .flow_width = 7}) ==
               "[\n  \"a\\\"b\"\n]");
    auto const accent = bq::make_tree<Tree>({{"", "\xC3\xA9"}});
    auto const interop_accent = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "\xC3\xA9"}});
    BOOST_TEST(both_profiles(accent, interop_accent,
                             {.indent = 2, .ascii = true, .flow_width = 10}) == R"(["\u00e9"])");
    BOOST_TEST(
        both_profiles(accent, interop_accent, {.indent = 2, .ascii = true, .flow_width = 9}) ==
        "[\n  \"\\u00e9\"\n]");
    BOOST_TEST(both_profiles(accent, interop_accent, {.indent = 2, .flow_width = 6}) ==
               "[\"\xC3\xA9\"]");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_writes_empty_text_and_lone_surrogates_in_interop, Tree,
                              documents) {
    auto const empty = bq::make_tree<Tree>({{"", ""}, {"", ""}});
    auto const interop_empty = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", ""}, {"", ""}});
    BOOST_TEST(both_profiles(empty, interop_empty, {.indent = 2, .flow_width = 8}) ==
               R"(["", ""])");
    auto const surrogate = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "\xED\xA0\x80"}});
    BOOST_TEST(round_trip(surrogate, interop, {.indent = 2, .flow_width = 10}) == R"(["\ud800"])");
    BOOST_TEST(round_trip(surrogate, interop, {.indent = 2, .flow_width = 9}) ==
               "[\n  \"\\ud800\"\n]");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_an_array_with_a_non_text_element_in_block, Tree,
                              documents) {
    auto const long_text = bq::make_tree<Tree>({{"", "abcd"}});
    BOOST_TEST(round_trip(long_text, native, {.indent = 2, .text_limit = 3, .flow_width = 80}) ==
               "[\n  {\n    \"$b64\": \"YWJjZA\"\n  }\n]");
    auto const bytes = bq::make_tree<Tree>({{"", "\xFF"}});
    BOOST_TEST(round_trip(bytes, native, {.indent = 2, .flow_width = 80}) ==
               "[\n  {\n    \"$b64\": \"/w\"\n  }\n]");
    auto const typed = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {"", "x"}, {"", {{bq::self, "1"}, {"$bq:t", "num"}}}});
    BOOST_TEST(round_trip(typed, interop, {.indent = 2, .flow_width = 80}) ==
               "[\n  \"x\",\n  1\n]");
    auto const alias_like = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "$$bq:x"}});
    BOOST_TEST(round_trip(alias_like, interop, {.indent = 2, .flow_width = 80}) == R"(["$bq:x"])");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_writes_only_innermost_arrays_on_one_line, Tree,
                              documents) {
    auto const native_tree = bq::make_tree<Tree>({{"", {{"", "x"}}}, {"", "y"}});
    auto const interop_tree = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {"", {{bq::self, "$bq:[]"}, {"", "x"}}}, {"", "y"}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 2, .flow_width = 80}) ==
               "[\n  [\"x\"],\n  \"y\"\n]");
    auto const empty = bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}}}});
    BOOST_TEST(round_trip(empty, interop, {.indent = 2, .flow_width = 80}) == "{\n  \"a\": []\n}");
    auto const mapping = bq::make_tree<Tree>({{"a", "x"}});
    BOOST_TEST(both_profiles(mapping, {.indent = 2, .flow_width = 80}) == "{\n  \"a\": \"x\"\n}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_has_no_effect_without_indent, Tree, documents) {
    auto const native_tree = bq::make_tree<Tree>({{"", "x"}, {"", "y"}});
    auto const interop_tree = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "x"}, {"", "y"}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.flow_width = 80}) == R"(["x","y"])");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_keeps_the_items_array_of_native_in_block, Tree,
                              documents) {
    auto const items = bq::make_tree<Tree>({{"k", "x"}, {"k", "y"}});
    BOOST_TEST(round_trip(items, native, {.indent = 2, .flow_width = 80}) ==
               "{\n  \"$key\": \"k\",\n  \"$items\": [\n    \"x\",\n    \"y\"\n  ]\n}");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(flow_width_counts_the_smallest_elements_exactly, Tree, documents) {
    auto const native_tree = bq::make_tree<Tree>({{"", ""}, {"", ""}, {"", ""}});
    auto const interop_tree =
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", ""}, {"", ""}, {"", ""}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 1, .flow_width = 12}) ==
               R"(["", "", ""])");
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.indent = 1, .flow_width = 11}) ==
               "[\n \"\",\n \"\",\n \"\"\n]");
}

#if BQ_TEST_UNREADABLE_PAYLOADS
// The block writer fails at its first line break, so only the flow check could read the large
// Payloads.
BOOST_AUTO_TEST_CASE(flow_width_rejects_many_or_large_payloads_without_reading_them) {
    bq::test::unreadable_bytes const large(std::size_t{1} << 20);
    for (std::size_t const count : {std::size_t{1}, std::size_t{10}, std::size_t{40}}) {
        for (auto const descriptor : {""sv, "$bq:[]"sv}) {
            auto const tree = bq::test::sequence_of_unreadable(large, count, "a", descriptor);
            std::string text(1, '.');
            auto const result =
                descriptor.empty()
                    ? bq::json.write(tree, text, native, {.indent = 2, .flow_width = 100})
                    : bq::json.write(tree, text, interop, {.indent = 2, .flow_width = 100});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((json::write_errc::sink_full == result.error().code), count);
        }
    }
}
#endif

BOOST_AUTO_TEST_SUITE_END()
