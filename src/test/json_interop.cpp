#include <bq/doc.hpp>
#include <bq/format/detail/interop_names.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/json/write.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>
#include <bq/path.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

constexpr auto interop = bq::format::interop;

template <class Tree>
std::expected<Tree, bq::json::read_error> interop_read(std::string_view text,
                                                       bq::json::read_options options = {}) {
    auto direct = bq::json::read<Tree>(text, interop, options);
    auto streamed = bq::json::read<Tree>(bq::test::input_only(text), interop, options);
    BOOST_TEST((direct == streamed));
    return direct;
}

template <class Tree>
std::expected<std::string, bq::json::write_error>
interop_write(Tree const& tree, bq::json::write_options options = {}) {
    std::string text;
    auto const result = bq::json::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), interop,
        options);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

// Reads text, writes the Document, and reads the output again: both Documents must equal.
template <class Tree>
bool round_trips(std::string_view text) {
    auto const first = interop_read<Tree>(text);
    if (!first) {
        BOOST_ERROR("cannot read " << text);
        return false;
    }
    auto const written = interop_write(*first);
    if (!written) {
        BOOST_ERROR("cannot write the Document of " << text);
        return false;
    }
    auto const second = interop_read<Tree>(*written);
    BOOST_TEST_REQUIRE(second.has_value(), "cannot read " << *written);
    return *first == *second;
}

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected) {
    auto const result = interop_read<Tree>(text);
    return result.has_value() && *result == expected && round_trips<Tree>(text);
}

template <class Tree>
bool writes_as(Tree const& tree, std::string_view expected, bq::json::write_options options = {}) {
    auto const result = interop_write(tree, options);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(*result == expected);
    auto const back = interop_read<Tree>(*result);
    return *result == expected && back.has_value() && *back == tree;
}

template <class Tree>
bool fails_with(Tree const& tree, bq::json::write_errc errc, void const* failing) {
    auto const result = interop_write(tree);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().errc == errc));
    BOOST_TEST(result.error().tree == failing);
    return !result.has_value() && result.error().errc == errc && result.error().tree == failing;
}

template <class Tree>
Tree const& first_child(Tree const& tree) {
    return std::ranges::begin(tree.children())->second;
}

template <class Tree>
Tree const& child(Tree const& tree, std::string_view key) {
    return std::ranges::find(tree.children(), key,
                             [](auto const& entry) { return std::string_view(entry.first); })
        ->second;
}

constexpr auto invalid_value = bq::json::write_errc::invalid_value;
constexpr auto invalid_text = bq::json::write_errc::invalid_text;

} // namespace

BOOST_AUTO_TEST_SUITE(json_interop)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_is_a_leaf_with_the_decoded_text, Tree, documents) {
    BOOST_TEST(reads_as(R"("x")", bq::make_tree<Tree>({{bq::self, "x"}})));
    BOOST_TEST(reads_as(R"("a\nbé")", bq::make_tree<Tree>({{bq::self, "a\nb\xC3\xA9"}})));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "x"}}), R"("x")"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_long_string_is_a_leaf_and_never_base64, Tree, documents) {
    std::string const long_text(1000, 'a');
    BOOST_TEST(reads_as('"' + long_text + '"', bq::make_tree<Tree>({{bq::self, long_text}})));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, long_text}}), '"' + long_text + '"'));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_object_is_untyped_children_in_member_order, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"b", "x"},
        {"a", {{"c", "y"}}},
    });
    BOOST_TEST(reads_as(R"({"b":"x","a":{"c":"y"}})", tree));
    BOOST_TEST(writes_as(tree, R"({"b":"x","a":{"c":"y"}})"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_names_are_kept_in_order, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append("a"sv), "x"},
        {"b", "z"},
        {bq::append("a"sv), "y"},
    });
    BOOST_TEST(reads_as(R"({"a":"x","b":"z","a":"y"})", tree));
    BOOST_TEST(writes_as(tree, R"({"a":"x","b":"z","a":"y"})"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(children_with_only_empty_keys_are_an_object, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append(""sv), "x"}, {bq::append(""sv), "y"}});
    BOOST_TEST(reads_as(R"({"":"x","":"y"})", tree));
    BOOST_TEST(writes_as(tree, R"({"":"x","":"y"})"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(native_marker_names_are_ordinary_names, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"$", "p"},
        {"$b64", "AAE"},
        {"$key", "k"},
        {"$items", "i"},
        {"$pairs", "q"},
        {"$b64:/w", "b"},
        {"$schema", "s"},
        {"$$x", "d"},
    });
    auto const text =
        R"({"$":"p","$b64":"AAE","$key":"k","$items":"i","$pairs":"q","$b64:/w":"b","$schema":"s","$$x":"d"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
    BOOST_TEST(reads_as(R"({"$b64":"AAE"})", bq::make_tree<Tree>({{"$b64", "AAE"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_name_or_string_gains_one_dollar_on_read, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"$$t:x", "$$t:a"},
        {"$$$t:x", "$$$t:a"},
        {"$$$$t:x", "$$$$t:a"},
        {"t:x", "t:a"},
        {"$t", "$t"},
    });
    auto const text = R"({"$t:x":"$t:a","$$t:x":"$$t:a","$$$t:x":"$$$t:a","t:x":"t:a","$t":"$t"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lone_surrogates_are_written_as_unicode_escapes, Tree, documents) {
    auto const high = "\xED\xA0\xBD"sv;
    auto const low = "\xED\xB8\x80"sv;
    auto const tree = bq::make_tree<Tree>({
        {std::string(high), std::string(low) + "a" + std::string(high)},
    });
    BOOST_TEST(reads_as(R"({"\ud83d":"\ude00a\ud83d"})", tree));
    BOOST_TEST(writes_as(tree, R"({"\ud83d":"\ude00a\ud83d"})"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "\xED\x9F\xBF"}}), "\"\xED\x9F\xBF\""));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(control_characters_are_written_as_escapes, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "\x00\x01\x1F\n\"\\\x7F"sv}});
    BOOST_TEST(writes_as(tree, "\"\\u0000\\u0001\\u001f\\n\\\"\\\\\x7F\""));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_escape_is_found_at_every_place_of_an_8_byte_word, Tree,
                              documents) {
    std::vector<std::pair<std::string, std::string>> sequences = {
        {"\"", "\\\""},
        {"\\", "\\\\"},
        {"\xED\xA0\x80", "\\ud800"},
        {"\xED\x9F\xBF", "\xED\x9F\xBF"},
    };
    constexpr std::string_view letters_from_backspace = "btn fr";
    for (char c = 0; c < 0x20; ++c) {
        auto const letter = c >= '\b' && c <= '\r' ? letters_from_backspace[c - '\b'] : ' ';
        sequences.emplace_back(std::string(1, c),
                               letter != ' ' ? std::string{'\\', letter}
                                             : std::format("\\u{:04x}", static_cast<int>(c)));
    }
    auto const cases = bq::test::escape_placements(sequences);
    for (auto const& [text, escaped] : cases) {
        BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, text}}), '"' + escaped + '"'));
        BOOST_TEST(writes_as(bq::make_tree<Tree>({{text, ""}}), "{\"" + escaped + "\":\"\"}"));
    }
}

template <class Tree>
Tree number(std::string_view token) {
    return bq::make_tree<Tree>({{bq::self, token}, {"$t:num", ""}});
}

template <class Tree>
Tree boolean(std::string_view token) {
    return bq::make_tree<Tree>({{bq::self, token}, {"$t:bool", ""}});
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_number_is_the_token_with_a_number_tag, Tree, documents) {
    for (auto const token : {"1"sv, "-0.5e3"sv, "0x1F"sv, "+.5"sv, "5."sv, "NaN"sv, "-Infinity"sv,
                             "+Infinity"sv, "0"sv, "-0"sv, "1E+2"sv, "0X0a"sv}) {
        BOOST_TEST(reads_as(token, number<Tree>(token)), token);
        BOOST_TEST(writes_as(number<Tree>(token), token), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_boolean_is_the_literal_with_a_boolean_tag, Tree, documents) {
    BOOST_TEST(reads_as("true", boolean<Tree>("true")));
    BOOST_TEST(reads_as("false", boolean<Tree>("false")));
    BOOST_TEST(writes_as(boolean<Tree>("true"), "true"));
    BOOST_TEST(writes_as(boolean<Tree>("false"), "false"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(numbers_and_booleans_are_members, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{bq::self, "1"}, {"$t:num", ""}}},
        {"b", {{bq::self, "true"}, {"$t:bool", ""}}},
        {"c", "1"},
        {"d", "true"},
    });
    auto const text = R"({"a":1,"b":true,"c":"1","d":"true"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
    BOOST_TEST(writes_as(tree,
                         "{\n  \"a\": 1,\n  \"b\": true,\n  \"c\": \"1\",\n  \"d\": \"true\"\n}",
                         {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_read_number_converts_from_its_payload, Tree, documents) {
    auto const tree = interop_read<Tree>(R"({"a":42})");
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(child(*tree, "a").template as<int>() == 42);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_tag_writes_a_string, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{bq::self, "1"}, {"$t:str", ""}}},
        {"b", {{bq::self, "$$t:x"}, {"$t:str", ""}}},
    });
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == R"({"a":"1","b":"$t:x"})");
    BOOST_TEST(round_trips<Tree>(*written));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tagged_payload_must_match_its_tag, Tree, documents) {
    for (auto const token :
         {""sv, "+"sv, "01"sv, "00"sv, "0x"sv, "."sv, "1e"sv, "1.2.3"sv, " 1"sv, "1 "sv, "inf"sv,
          "--1"sv, "0x1.5"sv, "1e1.5"sv, "true"sv, "Infinityx"sv, "nan"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, token}, {"$t:num", ""}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), token);
    }
    for (auto const token : {""sv, "1"sv, "True"sv, "yes"sv, "true "sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, token}, {"$t:bool", ""}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tag_child_with_content_is_invalid, Tree, documents) {
    auto const payload = bq::make_tree<Tree>({{bq::self, "1"}, {"$t:num", "x"}});
    BOOST_TEST(fails_with(payload, invalid_value, &first_child(payload)));
    auto const children = bq::make_tree<Tree>({{bq::self, "1"}, {"$t:num", {{"a", "x"}}}});
    BOOST_TEST(fails_with(children, invalid_value, &first_child(children)));
    auto const string = bq::make_tree<Tree>({{bq::self, "1"}, {"$t:str", "x"}});
    BOOST_TEST(fails_with(string, invalid_value, &first_child(string)));
    auto const boolean = bq::make_tree<Tree>({{bq::self, "true"}, {"$t:bool", {{"a", "x"}}}});
    BOOST_TEST(fails_with(boolean, invalid_value, &first_child(boolean)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_marker_payload_with_a_tag_child_is_invalid, Tree, documents) {
    for (auto const marker : {"$t:null"sv, "$t:arr"sv, "$t:obj"sv}) {
        for (auto const tag : {"$t:num"sv, "$t:bool"sv, "$t:str"sv}) {
            auto const tree = bq::make_tree<Tree>({{bq::self, marker}, {tag, ""}});
            BOOST_TEST(fails_with(tree, invalid_value, &tree), marker << ' ' << tag);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_tag_beside_other_children_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}, {"$t:num", ""}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "$t:num")));
    auto const first = bq::make_tree<Tree>({{"$t:bool", ""}, {"a", "x"}});
    BOOST_TEST(fails_with(first, invalid_value, &first_child(first)));
    auto const tagged = bq::make_tree<Tree>({{bq::self, "1"}, {"$t:num", ""}, {"a", "x"}});
    BOOST_TEST(fails_with(tagged, invalid_value, &tagged));
    auto const untagged = bq::make_tree<Tree>({{"$t:num", ""}});
    BOOST_TEST(fails_with(untagged, invalid_value, &untagged));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(tag_children_count_as_entries, Tree, documents) {
    BOOST_TEST(interop_read<Tree>("1", {.max_entries = 2}).has_value());
    BOOST_TEST(interop_read<Tree>("true", {.max_entries = 2}).has_value());
    BOOST_TEST(interop_read<Tree>(R"({"a":1})", {.max_entries = 3}).has_value());
    for (auto const& [text, limit] : {std::pair{"1"sv, 1uz},
                                      {"false"sv, 1uz},
                                      {R"({"a":1})"sv, 2uz},
                                      {R"({"a":"x","b":true})"sv, 3uz}}) {
        auto const result = interop_read<Tree>(text, {.max_entries = limit});
        BOOST_TEST_REQUIRE(!result.has_value(), text);
        BOOST_TEST((result.error().errc == bq::json::read_errc::entry_limit), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(null_is_a_leaf_with_the_null_marker, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "$t:null"}});
    BOOST_TEST(reads_as("null", tree));
    BOOST_TEST(writes_as(tree, "null"));
    BOOST_TEST(reads_as(R"("null")", bq::make_tree<Tree>({{bq::self, "null"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_has_the_array_marker_and_empty_keys, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::self, "$t:arr"},
        {bq::append(""sv), "x"},
        {bq::append(""sv), {{bq::self, "1"}, {"$t:num", ""}}},
        {bq::append(""sv), {{"a", "y"}}},
        {bq::append(""sv), {{bq::self, "$t:arr"}, {bq::append(""sv), "$t:null"}}},
    });
    BOOST_TEST(reads_as(R"(["x",1,{"a":"y"},[null]])", tree));
    BOOST_TEST(writes_as(tree, R"(["x",1,{"a":"y"},[null]])"));
    BOOST_TEST(writes_as(tree,
                         "[\n  \"x\",\n  1,\n  {\n    \"a\": \"y\"\n  },\n  [\n    null\n  ]\n]",
                         {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_containers_are_marker_leaves, Tree, documents) {
    auto const array = bq::make_tree<Tree>({{bq::self, "$t:arr"}});
    auto const object = bq::make_tree<Tree>({{bq::self, "$t:obj"}});
    BOOST_TEST(reads_as("[]", array));
    BOOST_TEST(reads_as("{}", object));
    BOOST_TEST(writes_as(array, "[]"));
    BOOST_TEST(writes_as(object, "{}"));
    auto const nested = bq::make_tree<Tree>({{"a", "$t:arr"}, {"b", "$t:obj"}});
    BOOST_TEST(reads_as(R"({"a":[],"b":{}})", nested));
    BOOST_TEST(writes_as(nested, "{\n  \"a\": [],\n  \"b\": {}\n}", {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_object_with_an_empty_name_stays_an_object, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"", {{bq::self, "1"}, {"$t:num", ""}}}});
    BOOST_TEST(reads_as(R"({"":1})", tree));
    BOOST_TEST(writes_as(tree, R"({"":1})"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_object_marker_is_accepted_on_an_object, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "$t:obj"}, {"a", "x"}});
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == R"({"a":"x"})");
    BOOST_TEST((interop_read<Tree>(*written) == bq::make_tree<Tree>({{"a", "x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_read_array_is_reached_by_position, Tree, documents) {
    auto const tree = interop_read<Tree>(R"({"b":[true,null]})");
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const* first = tree->find(bq::single("b") / bq::nth(0));
    BOOST_TEST_REQUIRE(first != nullptr);
    BOOST_TEST((*first == boolean<Tree>("true")));
    auto const* second = tree->find(bq::single("b") / bq::nth(1));
    BOOST_TEST_REQUIRE(second != nullptr);
    BOOST_TEST((*second == bq::make_tree<Tree>({{bq::self, "$t:null"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_full_example_reads_and_writes, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{bq::self, "1"}, {"$t:num", ""}}},
        {"b",
         {{bq::self, "$t:arr"},
          {bq::append(""sv), {{bq::self, "true"}, {"$t:bool", ""}}},
          {bq::append(""sv), "$t:null"}}},
        {"c", "$t:obj"},
        {"d", "x"},
        {"e", "$$t:arr"},
        {"$$t:k", "v"},
        {"$schema", "s"},
    });
    auto const text =
        R"({"a":1,"b":[true,null],"c":{},"d":"x","e":"$t:arr","$t:k":"v","$schema":"s"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(array_elements_count_as_entries, Tree, documents) {
    for (auto const& [text, limit] : {std::pair{"null"sv, 1uz},
                                      {"[]"sv, 1uz},
                                      {"{}"sv, 1uz},
                                      {R"(["x"])"sv, 2uz},
                                      {"[1]"sv, 3uz},
                                      {"[[],null]"sv, 3uz}}) {
        BOOST_TEST(interop_read<Tree>(text, {.max_entries = limit}).has_value(), text);
        if (limit > 1) {
            auto const result = interop_read<Tree>(text, {.max_entries = limit - 1});
            BOOST_TEST_REQUIRE(!result.has_value(), text);
            BOOST_TEST((result.error().errc == bq::json::read_errc::entry_limit), text);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_element_with_a_key_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{bq::self, "$t:arr"}, {bq::append(""sv), "x"}, {bq::append("a"sv), "y"}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_scalar_marker_with_children_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "$t:null"}, {"b", "x"}}}});
    BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)));
    auto const unknown = bq::make_tree<Tree>({{"a", {{bq::self, "$t:foo"}, {"b", "x"}}}});
    BOOST_TEST(fails_with(unknown, invalid_value, &first_child(unknown)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"b", "x"}}}});
    BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unknown_reserved_key_or_payload_is_invalid, Tree, documents) {
    auto const key = bq::make_tree<Tree>({{"a", "x"}, {"$t:foo", "y"}});
    BOOST_TEST(fails_with(key, invalid_value, &child(key, "$t:foo")));
    auto const payload = bq::make_tree<Tree>({{"a", "$t:foo"}});
    BOOST_TEST(fails_with(payload, invalid_value, &first_child(payload)));
    auto const root = bq::make_tree<Tree>({{bq::self, "$t:"}});
    BOOST_TEST(fails_with(root, invalid_value, &root));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_that_are_not_wtf8_are_invalid_text, Tree, documents) {
    auto const payload = bq::make_tree<Tree>({{"a", "\xFF"}});
    BOOST_TEST(fails_with(payload, invalid_text, &first_child(payload)));
    auto const key = bq::make_tree<Tree>({{"\xC0\xAF", "x"}});
    BOOST_TEST(fails_with(key, invalid_text, &first_child(key)));
    auto const paired = bq::make_tree<Tree>({{bq::self, "\xED\xA0\xBD\xED\xB8\x80"}});
    BOOST_TEST(fails_with(paired, invalid_text, &paired));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_sink_fails_without_a_tree, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}});
    std::string buffer(4, '.');
    auto const result = bq::json::write(tree, std::span(buffer), interop);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error() == bq::json::write_error{bq::json::write_errc::sink_full, 4}));
    BOOST_TEST(buffer == R"({"a")");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_native_writer_never_fails_on_interop_errors, Tree, documents) {
    for (auto const& tree : {bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"b", "x"}}}}),
                             bq::make_tree<Tree>({{"$t:foo", "\xFF"}})}) {
        std::string text;
        auto const result = bq::json::write(
            tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
        BOOST_TEST(result.has_value());
        BOOST_TEST((bq::json::read<Tree>(text) == tree));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_native_tag_is_the_same_as_no_tag, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}});
    std::string untagged;
    std::string tagged;
    (void)bq::json::write(
        tree, std::ranges::subrange(std::back_inserter(untagged), std::unreachable_sentinel));
    (void)bq::json::write(
        tree, std::ranges::subrange(std::back_inserter(tagged), std::unreachable_sentinel),
        bq::format::native, bq::json::write_options{.indent = 2});
    BOOST_TEST(tagged.size() > untagged.size());
    BOOST_TEST((bq::json::read<Tree>(tagged, bq::format::native) == tree));
    BOOST_TEST((bq::json::read<Tree>(untagged, bq::format::native, {}) == tree));
    BOOST_TEST((bq::json::read<Tree>(tagged) == bq::json::read<Tree>(untagged)));
}

std::filesystem::path bench_data_directory() {
    if (auto const* configured = std::getenv("BQ_JSON_BENCH_DATA")) {
        return configured;
    }
    return std::filesystem::path(__FILE__).parent_path() / "../../../json/bench/data";
}

std::vector<std::filesystem::path> bench_files() {
    std::vector<std::filesystem::path> files;
    std::error_code error;
    for (auto const& entry : std::filesystem::directory_iterator(bench_data_directory(), error)) {
        if (entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    return files;
}

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool is_identifier(std::string_view name) {
    auto const start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '$' || c == '_';
    };
    auto const part = [&](char c) { return start(c) || (c >= '0' && c <= '9'); };
    return !name.empty() && start(name.front()) && std::ranges::all_of(name.substr(1), part);
}

std::string_view written_text_of(std::string_view key_or_payload) {
    return bq::detail::object_format::interop_names::reserved_dollars(key_or_payload) >= 2
               ? key_or_payload.substr(1)
               : key_or_payload;
}

void json5_string(std::string_view text, std::string& out) {
    constexpr auto hex = "0123456789abcdef"sv;
    out += '\'';
    for (char const c : text) {
        auto const byte = static_cast<unsigned char>(c);
        if (c == '\'' || c == '\\') {
            out += '\\';
            out += c;
        } else if (byte < 0x20) {
            out += "\\u00";
            out += hex[byte >> 4];
            out += hex[byte & 0xF];
        } else {
            out += c;
        }
    }
    out += '\'';
}

template <class Tree>
std::string_view payload_of(Tree const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

template <class Tree>
void json5_text(Tree const& tree, std::string& out, std::size_t depth) {
    auto const new_line = [&](std::size_t level) {
        out += '\n';
        out.append(level * 2, ' ');
    };
    auto const payload = payload_of(tree);
    auto const& children = tree.children();
    if (children.empty()) {
        if (payload == "$t:null") {
            out += "null";
        } else if (payload == "$t:arr") {
            out += "[]";
        } else if (payload == "$t:obj") {
            out += "{}";
        } else {
            json5_string(written_text_of(payload), out);
        }
        return;
    }
    auto const& [first_key, first] = *std::ranges::begin(children);
    if (first_key == "$t:num"sv || first_key == "$t:bool"sv) {
        out += payload;
        return;
    }
    auto const is_array = payload == "$t:arr";
    out += is_array ? "[ // array" : "{ // object";
    for (auto const& [key, child] : children) {
        new_line(depth + 1);
        if (!is_array) {
            auto const name = written_text_of(key);
            if (is_identifier(name)) {
                out += name;
            } else {
                json5_string(name, out);
            }
            out += ": ";
        }
        json5_text(child, out, depth + 1);
        out += ',';
    }
    new_line(depth);
    out += is_array ? ']' : '}';
}

template <class Tree>
std::string json5_of(Tree const& tree) {
    std::string out = "/* JSON5 rendering */\n";
    json5_text(tree, out, 0);
    out += '\n';
    return out;
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_json5_rendering_reads_as_the_same_document, Tree, documents) {
    auto const text =
        R"({"a":1,"b":[true,null,-0.5e3],"c":{},"d":"x'\\\u0001","e":"$t:arr","$t:k":"v",)"
        R"("$schema":"s","a b":[],"":{"x":"y"}})";
    auto const tree = interop_read<Tree>(text);
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const json5 = json5_of(*tree);
    BOOST_TEST((interop_read<Tree>(json5) == tree), json5);
}

// Direct reads on bq::doc only: the files are large, and the other tests cover streamed input and
// the other Tree types.
BOOST_AUTO_TEST_CASE(bench_files_and_their_json5_rendering_round_trip) {
    auto const files = bench_files();
    if (files.empty()) {
        BOOST_TEST_MESSAGE("no bench files in " << bench_data_directory() << ": skipped");
        return;
    }
    for (auto const& file : files) {
        auto const tree = bq::json::read(contents(file), interop);
        BOOST_TEST_REQUIRE(tree.has_value(), file);
        auto const written = interop_write(*tree);
        BOOST_TEST_REQUIRE(written.has_value(), file);
        BOOST_TEST((bq::json::read(*written, interop) == tree), file);
        BOOST_TEST((bq::json::read(json5_of(*tree), interop) == tree), file);
    }
}

template <class Tree>
std::string native_written(Tree const& tree) {
    std::string text;
    auto const result = bq::json::write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
    BOOST_TEST_REQUIRE(result.has_value());
    return text;
}

template <class Tree>
std::vector<Tree> native_shaped() {
    return {
        bq::make_tree<Tree>({{bq::self, "\xFF\x00"sv}}),
        bq::make_tree<Tree>({{"\xFF\x41", "x"}, {"a", "\x01\x02"}}),
        bq::make_tree<Tree>({{bq::append("item"sv), "1"}, {bq::append("item"sv), "2"}}),
        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}}),
        bq::make_tree<Tree>({{bq::self, "server"}, {"port", "8080"}}),
        bq::make_tree<Tree>({{bq::self, "\xFE"}, {bq::append(""sv), "1"}, {bq::append(""sv)}}),
        bq::make_tree<Tree>({{"$x", "$t:a"}, {"$t:k", {{"$", "$$"}}}}),
        bq::make_tree<Tree>({{bq::self, std::string(300, 'a')}}),
        bq::make_tree<Tree>({{bq::append(""sv), "1"}, {bq::append(""sv), {{"x", "y"}}}}),
        Tree{},
    };
}

BOOST_AUTO_TEST_CASE_TEMPLATE(native_output_never_fails_the_interop_reader, Tree, documents) {
    for (auto const& tree : native_shaped<Tree>()) {
        auto const text = native_written(tree);
        BOOST_TEST(interop_read<Tree>(text).has_value(), text);
        BOOST_TEST(round_trips<Tree>(text), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(native_markers_read_as_interop_keys, Tree, documents) {
    auto const read_native_output = [](Tree const& tree) {
        return interop_read<Tree>(native_written(tree));
    };
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{bq::self, "\xFF"}})) ==
                bq::make_tree<Tree>({{"$b64", "/w"}})));
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})) ==
                bq::make_tree<Tree>({{"$", "p"}, {"a", "1"}})));
    BOOST_TEST(
        (read_native_output(bq::make_tree<Tree>({{bq::append("a"sv), "1"},
                                                 {bq::append("a"sv), "2"}})) ==
         bq::make_tree<Tree>(
             {{"$key", "a"}, {"$items", {{bq::self, "$t:arr"}, {bq::append(""sv), "1"},
                                          {bq::append(""sv), "2"}}}})));
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{"\xFE", "x"}})) ==
                bq::make_tree<Tree>({{"$b64:/g", "x"}})));
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{"$t:k", "$t:v"}})) ==
                bq::make_tree<Tree>({{"$$$t:k", "$$t:v"}})));
}

template <class Tree>
std::vector<Tree> interop_shaped() {
    return {
        bq::make_tree<Tree>({
            {"a", {{bq::self, "1"}, {"$t:num", ""}}},
            {"b",
             {{bq::self, "$t:arr"},
              {bq::append(""sv), {{bq::self, "true"}, {"$t:bool", ""}}},
              {bq::append(""sv), "$t:null"}}},
            {"c", "$t:obj"},
            {"d", "x"},
            {"e", "$$t:arr"},
            {"$$t:k", "v"},
            {"$schema", "s"},
        }),
        bq::make_tree<Tree>({{bq::append("a"sv), "x"}, {"b", "z"}, {bq::append("a"sv), "y"}}),
        bq::make_tree<Tree>({{"$", "p"}, {"$items", "i"}, {"$b64", "AAE"}, {"$b64:/w", "b"}}),
        bq::make_tree<Tree>({{"$key", "k"}, {"$pairs", "$t:arr"}, {"$$x", "d"}}),
        bq::make_tree<Tree>({{bq::self, "0x1F"}, {"$t:num", ""}}),
        bq::make_tree<Tree>({{bq::self, "NaN"}, {"$t:num", ""}}),
        bq::make_tree<Tree>({{bq::self, "$t:null"}}),
        bq::make_tree<Tree>({{bq::self, "$t:arr"}}),
        bq::make_tree<Tree>({{"", {{bq::self, "1"}, {"$t:num", ""}}}}),
        bq::make_tree<Tree>({{bq::self, "\xED\xA0\xBD"}}),
        bq::make_tree<Tree>({{bq::self, std::string(300, 'a')}}),
    };
}

BOOST_AUTO_TEST_CASE_TEMPLATE(interop_output_never_fails_the_native_reader, Tree, documents) {
    for (auto const& tree : interop_shaped<Tree>()) {
        auto const text = interop_write(tree);
        BOOST_TEST_REQUIRE(text.has_value());
        BOOST_TEST(bq::test::read<Tree>(*text).has_value(), *text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(interop_types_fold_into_native_text, Tree, documents) {
    auto const read_interop_output = [](Tree const& tree) {
        auto const text = interop_write(tree);
        BOOST_TEST_REQUIRE(text.has_value());
        return bq::test::read<Tree>(*text);
    };
    BOOST_TEST((read_interop_output(interop_shaped<Tree>().front()) ==
                bq::make_tree<Tree>({
                    {"a", "1"},
                    {"b", {{bq::append(""sv), "true"}, {bq::append(""sv)}}},
                    {"c", ""},
                    {"d", "x"},
                    {"e", "$t:arr"},
                    {"$t:k", "v"},
                    {"$schema", "s"},
                })));
    BOOST_TEST((read_interop_output(bq::make_tree<Tree>({{"$", "p"}, {"a", "1"}})) ==
                bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})));
    BOOST_TEST((read_interop_output(bq::make_tree<Tree>({{"$b64", "/w"}})) ==
                bq::make_tree<Tree>({{bq::self, "\xFF"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_interop_shaped_document_is_unchanged_by_the_native_profile,
                              Tree, documents) {
    for (auto const& tree : interop_shaped<Tree>()) {
        auto const text = native_written(tree);
        BOOST_TEST((bq::test::read<Tree>(text) == tree), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_name_as_a_key_is_invalid, Tree, documents) {
    for (auto const key : {"$t:arr"sv, "$t:obj"sv, "$t:null"sv, "$t:num"sv, "$t:bool"sv,
                           "$t:str"sv, "$t:"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", "x"}, {key, "y"}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(tree, key)), key);
        auto const nested = bq::make_tree<Tree>({{"a", {{key, ""}, {"b", "x"}}}});
        BOOST_TEST(fails_with(nested, invalid_value, &child(first_child(nested), key)), key);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_outside_the_typed_rules_is_invalid, Tree,
                              documents) {
    for (auto const payload : {"p"sv, "$$t:arr"sv, "$t:null"sv, "$t:foo"sv, "true"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, payload}, {"b", "x"}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), payload);
    }
}

BOOST_AUTO_TEST_SUITE_END()
