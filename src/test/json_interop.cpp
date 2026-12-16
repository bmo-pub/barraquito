#include <bq/doc.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/json.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>
#include <bq/path.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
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

constexpr auto interop = bq::profile::interop;

template <class Tree>
std::expected<Tree, bq::format::json::read_error>
interop_read(std::string_view text, bq::format::json::read_options options = {}) {
    auto direct = bq::json.read<Tree>(text, interop, options);
    auto streamed = bq::json.read<Tree>(bq::test::input_only(text), interop, options);
    BOOST_TEST((direct == streamed));
    return direct;
}

template <class Tree>
std::expected<std::string, bq::format::json::write_error>
interop_write(Tree const& tree, bq::format::json::write_options options = {}) {
    std::string text;
    auto const result = bq::json.write(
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
bool writes_as(Tree const& tree, std::string_view expected,
               bq::format::json::write_options options = {}) {
    auto const result = interop_write(tree, options);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(*result == expected);
    auto const back = interop_read<Tree>(*result);
    return *result == expected && back.has_value() && *back == tree;
}

template <class Tree>
bool fails_with(Tree const& tree, bq::format::json::write_errc errc, void const* failing) {
    auto const result = interop_write(tree);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc));
    BOOST_TEST(result.error().tree == failing);
    return !result.has_value() && result.error().code == errc && result.error().tree == failing;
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

constexpr auto invalid_value = bq::format::json::write_errc::invalid_value;
constexpr auto invalid_text = bq::format::json::write_errc::invalid_text;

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
        {"$$bq:x", "$$bq:a"},
        {"$$$bq:x", "$$$bq:a"},
        {"$$$$bq:x", "$$$$bq:a"},
        {"bq:x", "bq:a"},
        {"$bq", "$bq"},
        {"$t:x", "$t:a"},
    });
    auto const text =
        R"({"$bq:x":"$bq:a","$$bq:x":"$$bq:a","$$$bq:x":"$$$bq:a","bq:x":"bq:a","$bq":"$bq","$t:x":"$t:a"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
    BOOST_TEST(reads_as(R"("$bq:[]")", bq::make_tree<Tree>({{bq::self, "$$bq:[]"}})));
    BOOST_TEST(reads_as(R"("$bq:*a")", bq::make_tree<Tree>({{bq::self, "$$bq:*a"}})));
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
    return bq::make_tree<Tree>({{bq::self, token}, {"$bq:t", "num"}});
}

template <class Tree>
Tree boolean(std::string_view token) {
    return bq::make_tree<Tree>({{bq::self, token}, {"$bq:t", "bool"}});
}

template <class Tree>
Tree null_value() {
    return bq::make_tree<Tree>({{bq::self, "null"}, {"$bq:t", "null"}});
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_number_is_the_token_with_a_number_tag, Tree, documents) {
    for (auto const token : {"1"sv, "-0.5e3"sv, "0x1F"sv, "+.5"sv, "5."sv, "NaN"sv, "-Infinity"sv,
                             "+Infinity"sv, "0"sv, "-0"sv, "1E+2"sv, "0X0a"sv}) {
        BOOST_TEST(reads_as(token, number<Tree>(token)), token);
        BOOST_TEST(writes_as(number<Tree>(token), token), token);
    }
}

// The Interop JSON writer checks a number with is_number_token, so it must accept exactly the
// tokens that the parser reads as numbers.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_reader_and_the_writer_agree_on_the_number_grammar, Tree,
                              documents) {
    struct number_case {
        std::string_view token;
        bool is_number;
    };
    for (auto const [token, is_number] : std::initializer_list<number_case>{
             {"0", true},      {"7", true},        {"42", true},        {"+42", true},
             {"-42", true},    {"-0", true},       {".5", true},        {"5.", true},
             {"+.5", true},    {"-5.", true},      {"1.25", true},      {"1e5", true},
             {"1E+5", true},   {"1e-5", true},     {".5e1", true},      {"5.e1", true},
             {"0e0", true},    {"0x1F", true},     {"0X1f", true},      {"-0x1", true},
             {"+0xA", true},   {"Infinity", true}, {"-Infinity", true}, {"+Infinity", true},
             {"NaN", true},    {"-NaN", true},     {"+NaN", true},      {".", false},
             {"+", false},     {"-", false},       {"1e", false},       {"1e+", false},
             {"0x", false},    {"0x1.5", false},   {"0x1e+1", false},   {"01", false},
             {"-01", false},   {"Inf", false},     {"nan", false},      {"infinity", false},
             {"1..2", false},  {"--1", false},     {"+-1", false},      {"1_000", false},
             {"1.2.3", false}, {"e5", false},      {".e5", false},      {"1e5.5", false},
             {"0x-1", false},  {"x1", false},      {"++1", false},      {"NaNa", false},
         }) {
        auto const read = interop_read<Tree>(token);
        bool const reads_as_number = read.has_value() && *read == number<Tree>(token);
        BOOST_TEST(reads_as_number == is_number, token);
        BOOST_TEST(bq::format::json::detail::is_number_token(token) == is_number, token);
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
        {"a", number<Tree>("1")},
        {"b", boolean<Tree>("true")},
        {"c", "1"},
        {"d", "true"},
        {"e", null_value<Tree>()},
    });
    auto const text = R"({"a":1,"b":true,"c":"1","d":"true","e":null})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
    BOOST_TEST(writes_as(
        tree,
        "{\n  \"a\": 1,\n  \"b\": true,\n  \"c\": \"1\",\n  \"d\": \"true\",\n  \"e\": null\n}",
        {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(yaml_number_types_are_invalid, Tree, documents) {
    for (auto const type : {"int"sv, "float"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "42"}, {"$bq:t", type}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(first_child(tree), "$bq:t")), type);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_null_type_writes_null_whatever_the_payload, Tree, documents) {
    for (auto const payload : {"null"sv, "~"sv, ""sv, "Null"sv, "x"sv, "$$bq:x"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, payload}, {"$bq:t", "null"}}}});
        auto const written = interop_write(tree);
        BOOST_TEST_REQUIRE(written.has_value(), payload);
        BOOST_TEST(*written == R"({"a":null})", payload);
    }
    auto const unknown = bq::make_tree<Tree>({{"a", {{bq::self, "$bq:x"}, {"$bq:t", "null"}}}});
    auto const written = interop_write(unknown);
    BOOST_TEST_REQUIRE(!written.has_value());
    BOOST_TEST((written.error().code == bq::format::json::write_errc::invalid_value));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_read_number_converts_from_its_payload, Tree, documents) {
    auto const tree = interop_read<Tree>(R"({"a":42})");
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(child(*tree, "a").template as<int>() == 42);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_type_writes_a_string, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{bq::self, "1"}, {"$bq:t", "str"}}},
        {"b", {{bq::self, "$$bq:x"}, {"$bq:t", "str"}}},
        {"c", {{bq::self, ""}, {"$bq:t", "str"}}},
    });
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == R"({"a":"1","b":"$bq:x","c":""})");
    BOOST_TEST(round_trips<Tree>(*written));
    auto const reserved = bq::make_tree<Tree>({{bq::self, "$bq:x"}, {"$bq:t", "str"}});
    BOOST_TEST(fails_with(reserved, invalid_value, &reserved));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_typed_payload_must_match_its_type, Tree, documents) {
    for (auto const token :
         {""sv, "+"sv, "01"sv, "00"sv, "0x"sv, "."sv, "1e"sv, "1.2.3"sv, " 1"sv, "1 "sv, "inf"sv,
          "--1"sv, "0x1.5"sv, "1e1.5"sv, "true"sv, "Infinityx"sv, "nan"sv, ".inf"sv, "0o17"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, token}, {"$bq:t", "num"}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), token);
    }
    for (auto const token : {""sv, "1"sv, "True"sv, "yes"sv, "true "sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, token}, {"$bq:t", "bool"}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_attribute_with_children_or_no_text_is_invalid, Tree, documents) {
    auto const children = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", {{"a", "x"}}}});
    BOOST_TEST(fails_with(children, invalid_value, &first_child(children)));
    auto const both =
        bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", {{bq::self, "num"}, {"a", "x"}}}});
    BOOST_TEST(fails_with(both, invalid_value, &first_child(both)));
    auto const binary = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "\xFF"}});
    BOOST_TEST(fails_with(binary, invalid_value, &first_child(binary)));
    auto const empty = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", ""}});
    BOOST_TEST(fails_with(empty, invalid_value, &first_child(empty)));
    auto const anchor = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:a", {{"a", "x"}}}});
    BOOST_TEST(fails_with(anchor, invalid_value, &first_child(anchor)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_repeated_attribute_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{bq::self, "1"}, {bq::append("$bq:t"sv), "num"}, {bq::append("$bq:t"sv), "num"}});
    auto const second = std::ranges::next(std::ranges::begin(tree.children()));
    BOOST_TEST(fails_with(tree, invalid_value, &second->second));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(types_json_cannot_spell_are_invalid, Tree, documents) {
    for (auto const type :
         {"bin"sv, "binary"sv, "timestamp"sv, "!Ref"sv, "!<tag:example.com,2000:x>"sv, "seq"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:t", type}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(first_child(tree), "$bq:t")), type);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(anchors_are_invalid, Tree, documents) {
    auto const typed =
        bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", "num"}, {"$bq:a", "p"}}}});
    BOOST_TEST(fails_with(typed, invalid_value, &child(first_child(typed), "$bq:a")));
    auto const string = bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:a", "p"}}}});
    BOOST_TEST(fails_with(string, invalid_value, &child(first_child(string), "$bq:a")));
    auto const bad_name = bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:a", "a,b"}}}});
    BOOST_TEST(fails_with(bad_name, invalid_value, &child(first_child(bad_name), "$bq:a")));
    for (auto const descriptor : {"$bq:[]&s"sv, "$bq:{}&base"sv}) {
        auto const leaf = bq::make_tree<Tree>({{"a", descriptor}});
        BOOST_TEST(fails_with(leaf, invalid_value, &first_child(leaf)), descriptor);
    }
    auto const sequence = bq::make_tree<Tree>({{bq::self, "$bq:[]&s"}, {bq::append(""sv), "x"}});
    BOOST_TEST(fails_with(sequence, invalid_value, &sequence));
    auto const mapping = bq::make_tree<Tree>({{bq::self, "$bq:{}&base"}, {"a", "x"}});
    BOOST_TEST(fails_with(mapping, invalid_value, &mapping));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const repeat_then_extension =
        bq::make_tree<Tree>({{"a",
                              {{bq::self, "x"},
                               {bq::append("$bq:t"sv), "string"},
                               {bq::append("$bq:t"sv), "string"},
                               {"$bq:x", "1"}}}});
    auto const& repeated = std::next(first_child(repeat_then_extension).children().begin())->second;
    BOOST_TEST(fails_with(repeat_then_extension, invalid_value, &repeated));
    auto const anchor_then_extension =
        bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:a", "p"}, {"$bq:x", "1"}}}});
    BOOST_TEST(fails_with(anchor_then_extension, invalid_value,
                          &child(first_child(anchor_then_extension), "$bq:a")));
    auto const empty_type_then_anchor =
        bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:t", ""}, {"$bq:a", "p"}}}});
    BOOST_TEST(fails_with(empty_type_then_anchor, invalid_value,
                          &child(first_child(empty_type_then_anchor), "$bq:t")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(container_tags_are_invalid, Tree, documents) {
    for (auto const descriptor : {"$bq:[!GetAtt]"sv, "$bq:{set}"sv, "$bq:[bin]"sv,
                                  "$bq:{!include}"sv, "$bq:[!<a]b&c>]"sv}) {
        auto const leaf = bq::make_tree<Tree>({{"a", descriptor}});
        BOOST_TEST(fails_with(leaf, invalid_value, &first_child(leaf)), descriptor);
    }
    auto const sequence =
        bq::make_tree<Tree>({{bq::self, "$bq:[!GetAtt]"}, {bq::append(""sv), "x"}});
    BOOST_TEST(fails_with(sequence, invalid_value, &sequence));
    auto const mapping = bq::make_tree<Tree>({{bq::self, "$bq:{!include}"}, {"a", "x"}});
    BOOST_TEST(fails_with(mapping, invalid_value, &mapping));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(aliases_and_merge_keys_are_invalid, Tree, documents) {
    auto const alias = bq::make_tree<Tree>({{"a", "$bq:*base"}});
    BOOST_TEST(fails_with(alias, invalid_value, &first_child(alias)));
    auto const key_alias = bq::make_tree<Tree>({{"a", "x"}, {"$bq:*k", "v"}});
    BOOST_TEST(fails_with(key_alias, invalid_value, &child(key_alias, "$bq:*k")));
    auto const merge = bq::make_tree<Tree>({{"$bq:<<", "$bq:*base"}, {"a", "x"}});
    BOOST_TEST(fails_with(merge, invalid_value, &first_child(merge)));
    auto const anchored_alias = bq::make_tree<Tree>({{bq::self, "$bq:*b"}, {"$bq:a", "p"}});
    BOOST_TEST(fails_with(anchored_alias, invalid_value, &child(anchored_alias, "$bq:a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_descriptor_payload_with_attributes_is_invalid, Tree, documents) {
    for (auto const descriptor : {"$bq:[]"sv, "$bq:{}"sv}) {
        for (auto const type : {"num"sv, "bool"sv, "str"sv}) {
            auto const tree = bq::make_tree<Tree>({{bq::self, descriptor}, {"$bq:t", type}});
            BOOST_TEST(fails_with(tree, invalid_value, &tree), descriptor << ' ' << type);
        }
        auto const anchored = bq::make_tree<Tree>({{bq::self, descriptor}, {"$bq:a", "x"}});
        BOOST_TEST(fails_with(anchored, invalid_value, &child(anchored, "$bq:a")), descriptor);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_attribute_on_a_container_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}, {"$bq:t", "num"}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "$bq:t")));
    auto const first = bq::make_tree<Tree>({{"$bq:t", "bool"}, {"a", "x"}});
    BOOST_TEST(fails_with(first, invalid_value, &first_child(first)));
    auto const marked = bq::make_tree<Tree>({{bq::self, "$bq:{}"}, {"a", "x"}, {"$bq:a", "p"}});
    BOOST_TEST(fails_with(marked, invalid_value, &child(marked, "$bq:a")));
    auto const sequence = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"$bq:t", "num"}, {"", "x"}});
    BOOST_TEST(fails_with(sequence, invalid_value, &first_child(sequence)));
    auto const typed = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "num"}, {"a", "x"}});
    BOOST_TEST(fails_with(typed, invalid_value, &typed));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_extension_attribute_is_invalid, Tree, documents) {
    auto const tagged = bq::make_tree<Tree>({{bq::self, "0"}, {"$bq:x", "0"}});
    BOOST_TEST(fails_with(tagged, invalid_value, &first_child(tagged)));
    auto const typed = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "num"}, {"$bq:x", "1"}});
    BOOST_TEST(fails_with(typed, invalid_value, &child(typed, "$bq:x")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_typed_value_key_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}, {"$bq:(int)1", "y"}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "$bq:(int)1")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(attribute_children_alone_make_a_scalar, Tree, documents) {
    auto const null = bq::make_tree<Tree>({{"a", {{bq::self, ""}, {"$bq:t", "null"}}}});
    BOOST_TEST((interop_write(null) == R"({"a":null})"sv));
    auto const string = bq::make_tree<Tree>({{"a", {{bq::self, ""}, {"$bq:t", "str"}}}});
    BOOST_TEST((interop_write(string) == R"({"a":""})"sv));
    auto const untyped = bq::make_tree<Tree>({{"$bq:t", "num"}});
    BOOST_TEST(fails_with(untyped, invalid_value, &untyped));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(type_children_count_as_entries, Tree, documents) {
    BOOST_TEST(interop_read<Tree>("1", {.max_entries = 2}).has_value());
    BOOST_TEST(interop_read<Tree>("true", {.max_entries = 2}).has_value());
    BOOST_TEST(interop_read<Tree>("null", {.max_entries = 2}).has_value());
    BOOST_TEST(interop_read<Tree>(R"({"a":1})", {.max_entries = 3}).has_value());
    for (auto const& [text, limit] : {std::pair{"1"sv, 1uz},
                                      {"false"sv, 1uz},
                                      {"null"sv, 1uz},
                                      {R"({"a":1})"sv, 2uz},
                                      {R"({"a":"x","b":true})"sv, 3uz}}) {
        auto const result = interop_read<Tree>(text, {.max_entries = limit});
        BOOST_TEST_REQUIRE(!result.has_value(), text);
        BOOST_TEST((result.error().code == bq::format::json::read_errc::entry_limit), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(null_is_the_token_with_a_null_type, Tree, documents) {
    BOOST_TEST(reads_as("null", null_value<Tree>()));
    BOOST_TEST(writes_as(null_value<Tree>(), "null"));
    BOOST_TEST(reads_as(R"("null")", bq::make_tree<Tree>({{bq::self, "null"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_has_the_sequence_descriptor_and_empty_keys, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::self, "$bq:[]"},
        {bq::append(""sv), "x"},
        {bq::append(""sv), number<Tree>("1")},
        {bq::append(""sv), {{"a", "y"}}},
        {bq::append(""sv), {{bq::self, "$bq:[]"}, {bq::append(""sv), null_value<Tree>()}}},
    });
    BOOST_TEST(reads_as(R"(["x",1,{"a":"y"},[null]])", tree));
    BOOST_TEST(writes_as(tree, R"(["x",1,{"a":"y"},[null]])"));
    BOOST_TEST(writes_as(tree,
                         "[\n  \"x\",\n  1,\n  {\n    \"a\": \"y\"\n  },\n  [\n    null\n  ]\n]",
                         {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_containers_are_descriptor_leaves, Tree, documents) {
    auto const array = bq::make_tree<Tree>({{bq::self, "$bq:[]"}});
    auto const object = bq::make_tree<Tree>({{bq::self, "$bq:{}"}});
    BOOST_TEST(reads_as("[]", array));
    BOOST_TEST(reads_as("{}", object));
    BOOST_TEST(writes_as(array, "[]"));
    BOOST_TEST(writes_as(object, "{}"));
    auto const nested = bq::make_tree<Tree>({{"a", "$bq:[]"}, {"b", "$bq:{}"}});
    BOOST_TEST(reads_as(R"({"a":[],"b":{}})", nested));
    BOOST_TEST(writes_as(nested, "{\n  \"a\": [],\n  \"b\": {}\n}", {.indent = 2}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_object_with_an_empty_name_stays_an_object, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"", number<Tree>("1")}});
    BOOST_TEST(reads_as(R"({"":1})", tree));
    BOOST_TEST(writes_as(tree, R"({"":1})"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_mapping_descriptor_is_accepted_on_an_object, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "$bq:{}"}, {"a", "x"}});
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
    BOOST_TEST((*second == null_value<Tree>()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_full_example_reads_and_writes, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", number<Tree>("1")},
        {"b",
         {{bq::self, "$bq:[]"},
          {bq::append(""sv), boolean<Tree>("true")},
          {bq::append(""sv), null_value<Tree>()}}},
        {"c", "$bq:{}"},
        {"d", "x"},
        {"e", "$$bq:[]"},
        {"$$bq:k", "v"},
        {"$schema", "s"},
    });
    auto const text =
        R"({"a":1,"b":[true,null],"c":{},"d":"x","e":"$bq:[]","$bq:k":"v","$schema":"s"})";
    BOOST_TEST(reads_as(text, tree));
    BOOST_TEST(writes_as(tree, text));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(array_elements_count_as_entries, Tree, documents) {
    for (auto const& [text, limit] : {std::pair{"null"sv, 2uz},
                                      {"[]"sv, 1uz},
                                      {"{}"sv, 1uz},
                                      {R"(["x"])"sv, 2uz},
                                      {"[1]"sv, 3uz},
                                      {"[[],null]"sv, 4uz}}) {
        BOOST_TEST(interop_read<Tree>(text, {.max_entries = limit}).has_value(), text);
        if (limit > 1) {
            auto const result = interop_read<Tree>(text, {.max_entries = limit - 1});
            BOOST_TEST_REQUIRE(!result.has_value(), text);
            BOOST_TEST((result.error().code == bq::format::json::read_errc::entry_limit), text);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_element_with_a_key_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{bq::self, "$bq:[]"}, {bq::append(""sv), "x"}, {bq::append("a"sv), "y"}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "a")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_descriptor_that_does_not_parse_is_invalid, Tree, documents) {
    for (auto const descriptor :
         {"$bq:["sv, "$bq:{"sv, "$bq:[}"sv, "$bq:{]"sv, "$bq:[]x"sv, "$bq:{}&"sv, "$bq:[]a&b"sv}) {
        auto const leaf = bq::make_tree<Tree>({{"a", descriptor}});
        BOOST_TEST(fails_with(leaf, invalid_value, &first_child(leaf)), descriptor);
        auto const parent = bq::make_tree<Tree>({{"a", {{bq::self, descriptor}, {"", "x"}}}});
        BOOST_TEST(fails_with(parent, invalid_value, &first_child(parent)), descriptor);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"b", "x"}}}});
    BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unknown_reserved_key_or_payload_is_invalid, Tree, documents) {
    auto const key = bq::make_tree<Tree>({{"a", "x"}, {"$bq:foo", "y"}});
    BOOST_TEST(fails_with(key, invalid_value, &child(key, "$bq:foo")));
    auto const payload = bq::make_tree<Tree>({{"a", "$bq:foo"}});
    BOOST_TEST(fails_with(payload, invalid_value, &first_child(payload)));
    auto const root = bq::make_tree<Tree>({{bq::self, "$bq:"}});
    BOOST_TEST(fails_with(root, invalid_value, &root));
    auto const alias_without_name = bq::make_tree<Tree>({{bq::self, "$bq:*"}});
    BOOST_TEST(fails_with(alias_without_name, invalid_value, &alias_without_name));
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
    auto const result = bq::json.write(tree, std::span(buffer), interop);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error() ==
                bq::format::json::write_error{{bq::format::json::write_errc::sink_full, 4}}));
    BOOST_TEST(buffer == R"({"a")");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_native_writer_never_fails_on_interop_errors, Tree, documents) {
    for (auto const& tree : {bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"b", "x"}}}}),
                             bq::make_tree<Tree>({{"$bq:foo", "\xFF"}})}) {
        std::string text;
        auto const result = bq::json.write(
            tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel));
        BOOST_TEST(result.has_value());
        BOOST_TEST((bq::json.read<Tree>(text) == tree));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_native_tag_is_the_same_as_no_tag, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}});
    std::string untagged;
    std::string tagged;
    (void)bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(untagged), std::unreachable_sentinel));
    (void)bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(tagged), std::unreachable_sentinel),
        bq::profile::native, bq::format::json::write_options{.indent = 2});
    BOOST_TEST(tagged.size() > untagged.size());
    BOOST_TEST((bq::json.read<Tree>(tagged, bq::profile::native) == tree));
    BOOST_TEST((bq::json.read<Tree>(untagged, bq::profile::native, {}) == tree));
    BOOST_TEST((bq::json.read<Tree>(tagged) == bq::json.read<Tree>(untagged)));
}

#ifdef BQ_CORPUS_JSON_BENCH_DATA
std::vector<std::filesystem::path> boost_json_data_files() {
    std::vector<std::filesystem::path> files;
    for (auto const& entry : std::filesystem::directory_iterator(BQ_CORPUS_JSON_BENCH_DATA)) {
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
#endif

bool is_identifier(std::string_view name) {
    auto const start = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '$' || c == '_';
    };
    auto const part = [&](char c) { return start(c) || (c >= '0' && c <= '9'); };
    return !name.empty() && start(name.front()) && std::ranges::all_of(name.substr(1), part);
}

std::string_view written_text_of(std::string_view key_or_payload) {
    return bq::format::detail::interop::reserved_dollars(key_or_payload) >= 2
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
        if (payload == "$bq:[]") {
            out += "[]";
        } else if (payload == "$bq:{}") {
            out += "{}";
        } else {
            json5_string(written_text_of(payload), out);
        }
        return;
    }
    auto const& [first_key, first] = *std::ranges::begin(children);
    if (first_key == "$bq:t"sv) {
        out += payload;
        return;
    }
    auto const is_array = payload == "$bq:[]";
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
        R"({"a":1,"b":[true,null,-0.5e3],"c":{},"d":"x'\\\u0001","e":"$bq:[]","$bq:k":"v",)"
        R"("$schema":"s","a b":[],"":{"x":"y"}})";
    auto const tree = interop_read<Tree>(text);
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const json5 = json5_of(*tree);
    BOOST_TEST((interop_read<Tree>(json5) == tree), json5);
}

// Direct reads on bq::doc only: the files are large, and the other tests cover streamed input and
// the other Tree types.
#ifdef BQ_CORPUS_JSON_BENCH_DATA
BOOST_AUTO_TEST_CASE(boost_json_data_files_and_their_json5_rendering_round_trip) {
    auto const files = boost_json_data_files();
    BOOST_TEST_REQUIRE(files.size() == 14u);
    for (auto const& file : files) {
        auto const tree = bq::json.read(contents(file), interop);
        BOOST_TEST_REQUIRE(tree.has_value(), file);
        auto const written = interop_write(*tree);
        BOOST_TEST_REQUIRE(written.has_value(), file);
        BOOST_TEST((bq::json.read(*written, interop) == tree), file);
        BOOST_TEST((bq::json.read(json5_of(*tree), interop) == tree), file);
    }
}
#endif

template <class Tree>
std::string native_written(Tree const& tree) {
    std::string text;
    auto const result = bq::json.write(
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
        bq::make_tree<Tree>({{"$x", "$bq:a"}, {"$bq:k", {{"$", "$$"}}}}),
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
    BOOST_TEST((read_native_output(
                    bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}})) ==
                bq::make_tree<Tree>(
                    {{"$key", "a"},
                     {"$items",
                      {{bq::self, "$bq:[]"}, {bq::append(""sv), "1"}, {bq::append(""sv), "2"}}}})));
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{"\xFE", "x"}})) ==
                bq::make_tree<Tree>({{"$b64:/g", "x"}})));
    BOOST_TEST((read_native_output(bq::make_tree<Tree>({{"$bq:k", "$bq:v"}})) ==
                bq::make_tree<Tree>({{"$$$bq:k", "$$bq:v"}})));
}

template <class Tree>
std::vector<Tree> interop_shaped() {
    return {
        bq::make_tree<Tree>({
            {"a", number<Tree>("1")},
            {"b",
             {{bq::self, "$bq:[]"},
              {bq::append(""sv), boolean<Tree>("true")},
              {bq::append(""sv), null_value<Tree>()}}},
            {"c", "$bq:{}"},
            {"d", "x"},
            {"e", "$$bq:[]"},
            {"$$bq:k", "v"},
            {"$schema", "s"},
        }),
        bq::make_tree<Tree>({{bq::append("a"sv), "x"}, {"b", "z"}, {bq::append("a"sv), "y"}}),
        bq::make_tree<Tree>({{"$", "p"}, {"$items", "i"}, {"$b64", "AAE"}, {"$b64:/w", "b"}}),
        bq::make_tree<Tree>({{"$key", "k"}, {"$pairs", "$bq:[]"}, {"$$x", "d"}}),
        number<Tree>("0x1F"),
        number<Tree>("NaN"),
        null_value<Tree>(),
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}}),
        bq::make_tree<Tree>({{"", number<Tree>("1")}}),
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
                    {"e", "$bq:[]"},
                    {"$bq:k", "v"},
                    {"$schema", "s"},
                })));
    BOOST_TEST((read_interop_output(bq::make_tree<Tree>({{"$", "p"}, {"a", "1"}})) ==
                bq::make_tree<Tree>({{bq::self, "p"}, {"a", "1"}})));
    BOOST_TEST((read_interop_output(bq::make_tree<Tree>({{"$b64", "/w"}})) ==
                bq::make_tree<Tree>({{bq::self, "\xFF"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_interop_shaped_document_is_unchanged_by_the_native_profile, Tree,
                              documents) {
    for (auto const& tree : interop_shaped<Tree>()) {
        auto const text = native_written(tree);
        BOOST_TEST((bq::test::read<Tree>(text) == tree), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_name_as_a_key_is_invalid, Tree, documents) {
    for (auto const key :
         {"$bq:t"sv, "$bq:a"sv, "$bq:<<"sv, "$bq:*x"sv, "$bq:[]"sv, "$bq:{}"sv, "$bq:"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", "x"}, {key, "y"}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(tree, key)), key);
        auto const nested = bq::make_tree<Tree>({{"a", {{key, ""}, {"b", "x"}}}});
        BOOST_TEST(fails_with(nested, invalid_value, &child(first_child(nested), key)), key);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_children_outside_the_typed_rules_is_invalid, Tree,
                              documents) {
    for (auto const payload : {"p"sv, "$$bq:[]"sv, "$bq:foo"sv, "$bq:*x"sv, "true"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, payload}, {"b", "x"}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &first_child(tree)), payload);
    }
}

BOOST_AUTO_TEST_SUITE_END()
