#include <bq/doc.hpp>
#include <bq/format/json.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <ryml_all.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <iterator>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

constexpr auto interop = bq::profile::interop;

template <class Tree>
std::expected<Tree, bq::format::yaml::read_error> interop_read(std::string_view text) {
    return bq::yaml.read<Tree>(text, interop);
}

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected) {
    auto const result = interop_read<Tree>(text);
    if (!result) {
        BOOST_TEST_MESSAGE("cannot read " << text << " at " << result.error().offset);
        return false;
    }
    return *result == expected;
}

[[noreturn]] void throw_parse_error(c4::csubstr message, c4::yml::ErrorDataParse const& data,
                                    void*) {
    throw std::runtime_error(std::string(message.str, message.len) + " at line " +
                             std::to_string(data.ymlloc.line));
}

[[noreturn]] void throw_basic_error(c4::csubstr message, c4::yml::ErrorDataBasic const&, void*) {
    throw std::runtime_error(std::string(message.str, message.len));
}

ryml::Tree parsed(std::string const& text) {
    ryml::Callbacks callbacks;
    callbacks.set_error_parse(throw_parse_error).set_error_basic(throw_basic_error);
    ryml::EventHandlerTree handler(callbacks);
    ryml::Parser parser(&handler);
    return ryml::parse_in_arena(&parser, ryml::csubstr(text.data(), text.size()));
}

std::string_view view(c4::csubstr text) {
    return {text.str, text.len};
}

template <class Tree>
std::expected<std::string, bq::format::yaml::write_error> interop_write(Tree const& tree) {
    std::string text;
    auto const result = bq::yaml.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), interop);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

// Writes the Document, checks that rapidyaml parses the text, and reads the text again.
template <class Tree>
bool writes_as(Tree const& tree, std::string_view expected) {
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == expected);
    try {
        (void)parsed(*written);
    } catch (std::runtime_error const& error) {
        BOOST_ERROR("rapidyaml fails on:\n" << *written << "\n" << error.what());
    }
    auto const back = interop_read<Tree>(*written);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *written);
    return *written == expected && back.has_value() && *back == tree;
}

template <class Tree>
bool fails_with(Tree const& tree, bq::format::yaml::write_errc errc, void const* failing) {
    auto const result = interop_write(tree);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc));
    BOOST_TEST(result.error().tree == failing);
    return result.error().code == errc && result.error().tree == failing;
}

template <class Tree>
std::expected<std::string, bq::format::json::write_error> json_write(Tree const& tree) {
    std::string text;
    auto const result = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), interop);
    if (!result) {
        return std::unexpected(result.error());
    }
    return text;
}

// Reads text, writes the Document, and reads the output again: both Documents must be equal.
template <class Tree>
bool round_trips(std::string_view text) {
    auto const first = interop_read<Tree>(text);
    BOOST_TEST_REQUIRE(first.has_value(), "cannot read " << text);
    auto const written = interop_write(*first);
    BOOST_TEST_REQUIRE(written.has_value(), "cannot write the Document of " << text);
    auto const second = interop_read<Tree>(*written);
    BOOST_TEST_REQUIRE(second.has_value(), "cannot read " << *written);
    BOOST_TEST((*first == *second), text << "\nwritten as\n" << *written);
    return *first == *second;
}

template <class Tree>
Tree typed(std::string_view token, std::string_view type) {
    return bq::make_tree<Tree>({{bq::self, std::string(token)}, {"$bq:t", std::string(type)}});
}

template <class Tree>
Tree const& child(Tree const& tree, std::string_view key) {
    return std::ranges::find(tree.children(), key,
                             [](auto const& entry) { return std::string_view(entry.first); })
        ->second;
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_interop)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_in_any_style_is_a_leaf_with_the_text, Tree, documents) {
    for (auto const text : {"x"sv, "'x'"sv, "\"x\""sv, "|-\n  x"sv, ">-\n  x"sv, "!!str x"sv}) {
        BOOST_TEST(reads_as(text, bq::make_tree<Tree>({{bq::self, "x"}})), text);
    }
    BOOST_TEST(reads_as("!!str 42", bq::make_tree<Tree>({{bq::self, "42"}})));
    BOOST_TEST(reads_as("'42'", bq::make_tree<Tree>({{bq::self, "42"}})));
    BOOST_TEST(reads_as("'true'", bq::make_tree<Tree>({{bq::self, "true"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(core_types_are_the_token_with_a_type_child, Tree, documents) {
    for (auto const token : {"42"sv, "-7"sv, "+3"sv, "0x1F"sv, "0o17"sv}) {
        BOOST_TEST(reads_as(token, typed<Tree>(token, "int")), token);
    }
    for (auto const token : {"1.5"sv, "-.5"sv, "1e3"sv, "2.E-4"sv, ".inf"sv, "-.Inf"sv, ".NaN"sv}) {
        BOOST_TEST(reads_as(token, typed<Tree>(token, "float")), token);
    }
    for (auto const token : {"true"sv, "False"sv, "TRUE"sv}) {
        BOOST_TEST(reads_as(token, typed<Tree>(token, "bool")), token);
    }
    for (auto const token : {"null"sv, "Null"sv, "NULL"sv, "~"sv}) {
        BOOST_TEST(reads_as(token, typed<Tree>(token, "null")), token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_is_a_descriptor_with_elements_under_empty_keys, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::self, "$bq:[]"},
        {"", typed<Tree>("1", "int")},
        {"", "x"},
    });
    BOOST_TEST(reads_as("[1, x]", expected));
    BOOST_TEST(reads_as("- 1\n- x\n", expected));
    BOOST_TEST(reads_as("!!seq [1, x]", expected));
    BOOST_TEST(reads_as("[]", bq::make_tree<Tree>({{bq::self, "$bq:[]"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_mapping_is_untyped_children_or_a_descriptor_when_empty, Tree,
                              documents) {
    auto const expected = bq::make_tree<Tree>({
        {"a", "x"},
        {"b", {{"c", typed<Tree>("true", "bool")}}},
        {"d", {{bq::self, "$bq:{}"}}},
        {"a", "y"},
    });
    BOOST_TEST(reads_as("a: x\nb:\n  c: true\nd: {}\na: y\n", expected));
    BOOST_TEST(reads_as("!!map {a: x, b: {c: true}, d: !!map {}, a: y}", expected));
    BOOST_TEST(reads_as("{}", bq::make_tree<Tree>({{bq::self, "$bq:{}"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_of_any_scalar_type_are_text_keys, Tree, documents) {
    BOOST_TEST(
        reads_as("200: a\ntrue: b\nnull: c\n!!int 7: d\n",
                 bq::make_tree<Tree>({{"200", "a"}, {"true", "b"}, {"null", "c"}, {"7", "d"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_value_is_a_null_scalar_with_an_empty_token, Tree,
                              documents) {
    BOOST_TEST(reads_as("a:\n", bq::make_tree<Tree>({{"a", typed<Tree>("", "null")}})));
    BOOST_TEST(reads_as(
        "- \n- x\n",
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", typed<Tree>("", "null")}, {"", "x"}})));
    BOOST_TEST(reads_as("!!null ''", typed<Tree>("", "null")));
    BOOST_TEST(reads_as("", Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_key_or_string_gains_one_dollar, Tree, documents) {
    BOOST_TEST(reads_as("$bq:t: $bq:[]\n$$bq:x: y\n",
                        bq::make_tree<Tree>({{"$$bq:t", "$$bq:[]"}, {"$$$bq:x", "y"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(containers_and_core_scalars_are_written_in_block_style, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", typed<Tree>("42", "int")},
        {"b", "x"},
        {"c",
         {{bq::self, "$bq:[]"},
          {"", typed<Tree>("1.5", "float")},
          {"", typed<Tree>("True", "bool")}}},
        {"d", {{bq::self, "$bq:{}"}}},
        {"e", {{bq::self, "$bq:[]"}}},
        {"f", {{"g", typed<Tree>("~", "null")}}},
    });
    BOOST_TEST(writes_as(tree, "a: 42\nb: x\nc:\n  - 1.5\n  - True\nd: {}\ne: []\nf:\n  g: ~\n"));
}

// A type is omitted only when rapidyaml reads the token plain, as it is, and the Core schema
// gives it that type. After a tag, text that is not a Core token is quoted by the string rules.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_type_is_written_only_when_core_reads_the_token_otherwise, Tree,
                              documents) {
    struct row {
        std::string_view token;
        std::string_view type;
        std::string_view written;
    };
    for (auto const [token, type, written] : {
             row{"42", "int", "42"},
             row{"-7", "int", "-7"},
             row{"+3", "int", "+3"},
             row{"0x1F", "int", "0x1F"},
             row{"0o17", "int", "0o17"},
             row{"0X1F", "int", "!!int \"0X1F\""},
             row{"-0x1F", "int", "!!int \"-0x1F\""},
             row{"abc", "int", "!!int abc"},
             row{"42", "float", "!!float 42"},
             row{"1.5", "float", "1.5"},
             row{"-.5", "float", "-.5"},
             row{"5.", "float", "5."},
             row{"1e3", "float", "1e3"},
             row{"2.E-4", "float", "2.E-4"},
             row{".inf", "float", ".inf"},
             row{"-.Inf", "float", "-.Inf"},
             row{"+.INF", "float", "+.INF"},
             row{".NaN", "float", ".NaN"},
             row{"-.nan", "float", "!!float \"-.nan\""},
             row{"1.5", "int", "!!int 1.5"},
             row{"true", "bool", "true"},
             row{"FALSE", "bool", "FALSE"},
             row{"yes", "bool", "!!bool yes"},
             row{"tRue", "bool", "!!bool tRue"},
             row{"null", "null", "null"},
             row{"Null", "null", "Null"},
             row{"~", "null", "~"},
             row{"nil", "null", "!!null nil"},
             row{"a b", "timestamp", "!!timestamp a b"},
             row{"x", "!Ref", "!Ref x"},
         }) {
        auto const tree = bq::make_tree<Tree>({{"a", typed<Tree>(token, type)}});
        auto const text = interop_write(tree);
        BOOST_TEST_REQUIRE(text.has_value());
        BOOST_TEST(*text == "a: " + std::string(written) + '\n');
        auto const yaml = parsed(*text);
        auto const node = yaml.crootref()["a"];
        BOOST_TEST(view(node.val()) == token);
        BOOST_TEST(node.has_val_tag() == written.starts_with('!'));
        if (type.starts_with('!')) {
            continue;
        }
        auto const back = interop_read<Tree>(*text);
        BOOST_TEST((back.has_value() && *back == tree), *text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_null_token_is_written_empty_except_at_the_root, Tree,
                              documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", typed<Tree>("", "null")}}), "a:\n"));
    BOOST_TEST(writes_as(
        bq::make_tree<Tree>(
            {{bq::self, "$bq:[]"}, {"", typed<Tree>("", "null")}, {"", typed<Tree>("", "null")}}),
        "-\n-\n"));
    BOOST_TEST(writes_as(typed<Tree>("", "null"), "!!null \"\"\n"));
    BOOST_TEST(writes_as(Tree(), "\"\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(types_outside_the_yaml_repository_are_invalid, Tree, documents) {
    for (auto const type : {"num"sv, "uint8"sv, "55799"sv, "datetime"sv, "[[]]"sv, "Int"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", typed<Tree>("1", type)}});
        auto const& scalar = std::ranges::begin(tree.children())->second;
        BOOST_TEST(fails_with(tree, bq::format::yaml::write_errc::invalid_value,
                              &std::ranges::begin(scalar.children())->second),
                   type);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const bad_anchor_then_extension =
        bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"$bq:a", "a,b"}, {"$bq:x", "1"}}}});
    BOOST_TEST(fails_with(bad_anchor_then_extension, bq::format::yaml::write_errc::invalid_value,
                          &child(child(bad_anchor_then_extension, "a"), "$bq:a")));
    auto const empty_type_then_repeat =
        bq::make_tree<Tree>({{"a",
                              {{bq::self, "x"},
                               {bq::append("$bq:t"sv), ""},
                               {bq::append("$bq:t"sv), "str"}}}});
    BOOST_TEST(fails_with(empty_type_then_repeat, bq::format::yaml::write_errc::invalid_value,
                          &child(child(empty_type_then_repeat, "a"), "$bq:t")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(qualifiers_outside_the_yaml_repository_are_invalid, Tree, documents) {
    for (auto const descriptor :
         {"$bq:[55799]"sv, "$bq:{.}"sv, "$bq:[[[]]]"sv, "$bq:{num}"sv, "$bq:[uint8]"sv}) {
        auto const leaf = bq::make_tree<Tree>({{"a", descriptor}});
        BOOST_TEST(fails_with(leaf, bq::format::yaml::write_errc::invalid_value,
                              &std::ranges::begin(leaf.children())->second),
                   descriptor);
        auto const container = bq::make_tree<Tree>({{bq::self, descriptor}, {"", "x"}});
        BOOST_TEST(fails_with(container, bq::format::yaml::write_errc::invalid_value, &container),
                   descriptor);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repository_names_local_and_verbatim_tags_are_written, Tree,
                              documents) {
    for (auto const name :
         {"str"sv, "seq"sv, "map"sv, "null"sv, "bool"sv, "int"sv, "float"sv, "binary"sv,
          "timestamp"sv, "merge"sv, "set"sv, "omap"sv, "pairs"sv, "value"sv, "yaml"sv, "bin"sv,
          "!Ref"sv, "!<tag:example.com,2000:x>"sv, "!<tag:yaml.org,2002:foo>"sv}) {
        BOOST_TEST(interop_write(typed<Tree>("x", name)).has_value(), name);
        if (name != "bin") {
            auto const descriptor = "$bq:[" + std::string(name) + "]";
            BOOST_TEST(
                interop_write(bq::make_tree<Tree>({{bq::self, descriptor}, {"", "x"}})).has_value(),
                name);
        }
    }
    BOOST_TEST(
        writes_as(typed<Tree>("x", "!<tag:yaml.org,2002:foo>"), "!<tag:yaml.org,2002:foo> x\n"));
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({{bq::self, "$bq:{!<tag:yaml.org,2002:foo>}"}, {"a", "x"}}),
                  "!<tag:yaml.org,2002:foo>\na: x\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_typed_value_key_is_invalid, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}, {"$bq:(int)1", "y"}});
    BOOST_TEST(fails_with(tree, bq::format::yaml::write_errc::invalid_value,
                          &std::ranges::next(std::ranges::begin(tree.children()))->second));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_string_type_is_written_as_a_string, Tree, documents) {
    auto const written = interop_write(bq::make_tree<Tree>({{"a", typed<Tree>("42", "str")}}));
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == "a: \"42\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_that_read_as_another_type_are_quoted, Tree, documents) {
    for (auto const text : {"42"sv, "1.5"sv, ".inf"sv, "true"sv, "Null"sv, "~"sv, "yes"sv, "Off"sv,
                            "y"sv, "0o17"sv, "-1"sv, ""sv, " a"sv, "a: b"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", std::string(text)}});
        BOOST_TEST(writes_as(tree, "a: \"" + std::string(text) + "\"\n"), text);
    }
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", "x y"}}), "a: x y\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_are_plain_up_to_128_bytes, Tree, documents) {
    auto const plain = std::string(128, 'a');
    auto const longer = std::string(129, 'a');
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", plain}}), "a: " + plain + '\n'));
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({{"a", longer}}),
                  "a: \"" + std::string(120, 'a') + "\\\n  " + std::string(9, 'a') + "\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(multi_line_strings_are_literal_blocks_up_to_16_kib, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", "x\ny\n"}, {"b", "x\ny"}}),
                         "a: |\n  x\n  y\nb: |-\n  x\n  y\n"));
    std::string at_limit;
    while (at_limit.size() < 16384) {
        at_limit += "abcdefg\n";
    }
    BOOST_TEST_REQUIRE(at_limit.size() == 16384);
    auto const over_limit = at_limit + "x";
    auto const literal = interop_write(bq::make_tree<Tree>({{"a", at_limit}}));
    BOOST_TEST_REQUIRE(literal.has_value());
    BOOST_TEST(literal->starts_with("a: |\n  abcdefg\n"));
    auto const quoted = interop_write(bq::make_tree<Tree>({{"a", over_limit}}));
    BOOST_TEST_REQUIRE(quoted.has_value());
    BOOST_TEST(quoted->starts_with("a: \"abcdefg\\nabcdefg"));
    BOOST_TEST(quoted->find("\\\n  ") != std::string::npos);
    for (auto const& text : {at_limit, over_limit}) {
        auto const tree = bq::make_tree<Tree>({{"a", text}});
        auto const back = interop_read<Tree>(*interop_write(tree));
        BOOST_TEST((back.has_value() && *back == tree));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(long_text_is_double_quoted_and_wrapped_at_any_length, Tree,
                              documents) {
    auto const text = std::string(40000, 'a') + " b";
    auto const tree = bq::make_tree<Tree>({{"a", text}, {"b", typed<Tree>(text, "!Ref")}});
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(written->starts_with("a: \"" + std::string(120, 'a') + "\\\n  "));
    BOOST_TEST(written->find("b: !Ref \"" + std::string(120, 'a') + "\\\n  ") != std::string::npos);
    auto const back = interop_read<Tree>(*written);
    BOOST_TEST_REQUIRE(back.has_value());
    BOOST_TEST(
        (std::ranges::begin(back->children())->second == bq::make_tree<Tree>({{bq::self, text}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_plain_merge_key_name_is_quoted, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"<<", "x"}});
    BOOST_TEST(writes_as(tree, "\"<<\": x\n"));
    BOOST_TEST(reads_as("'<<': x\n", tree));
    BOOST_TEST(reads_as("!!str <<: x\n", tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_typed_scalar_gains_one_dollar, Tree, documents) {
    BOOST_TEST(reads_as("- !Ref $bq:[]\n- !Ref \"$bq:x\"\n- !!int $$bq:y\n",
                        bq::make_tree<Tree>({{bq::self, "$bq:[]"},
                                             {"", typed<Tree>("$$bq:[]", "!Ref")},
                                             {"", typed<Tree>("$$bq:x", "!Ref")},
                                             {"", typed<Tree>("$$$bq:y", "int")}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_typed_scalar_loses_one_dollar_on_write, Tree, documents) {
    BOOST_TEST(writes_as(typed<Tree>("$$bq:[]", "!Ref"), "!Ref \"$bq:[]\"\n"));
    BOOST_TEST(writes_as(typed<Tree>("$$bq:x", "!Ref"), "!Ref \"$bq:x\"\n"));
    auto const unknown = typed<Tree>("$bq:x", "!Ref");
    BOOST_TEST(fails_with(unknown, bq::format::yaml::write_errc::invalid_value, &unknown));
    auto const descriptor = typed<Tree>("$bq:[]", "!Ref");
    BOOST_TEST(fails_with(descriptor, bq::format::yaml::write_errc::invalid_value, &descriptor));
    BOOST_TEST(round_trips<Tree>("- !Ref $bq:[]\n- !Ref \"$bq:x\"\n- !!int $$bq:y\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_key_or_string_loses_one_dollar_on_write, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"$$bq:t", "$$bq:[]"}, {"$$$bq:x", "z"}}),
                         "\"$bq:t\": \"$bq:[]\"\n\"$$bq:x\": z\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(untagged_yaml_round_trips_through_a_document, Tree, documents) {
    for (auto const text : {
             "a: 1\nb: 0x1F\nc: 0o17\nd: -.inf\ne: .NaN\nf: True\ng: ~\nh:\ni: NULL\n"sv,
             "- 1\n- 'x'\n- \"42\"\n-\n- [a, [b, []], {}]\n- {c: d}\n"sv,
             "a: {b: {c: [1, 2.5, null]}}\nx: |\n  line\n  more\n"sv,
             "key: yes\nother: no\n200: on\ntrue: off\n"sv,
             "!!int 42"sv,
             "!!float 42"sv,
             "!!int abc"sv,
             "!!bool yes"sv,
             "!!null nil"sv,
             "!!null ''"sv,
             "!!str 42"sv,
             "x"sv,
             "''"sv,
             ""sv,
             "a: !!float 1\nb: [!!str true, !!int 0X1F]\n"sv,
             "\"<<\": x\n"sv,
             "$bq:t: $bq:[]\n"sv,
         }) {
        BOOST_TEST(round_trips<Tree>(text), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(yaml_bools_nulls_and_containers_are_written_as_json, Tree,
                              documents) {
    auto const document =
        interop_read<Tree>("c: true\nd: false\ne: null\nf: ~\ng:\nh: [x, []]\ni: {}\nj: '42'\n");
    BOOST_TEST_REQUIRE(document.has_value());
    auto const json = json_write(*document);
    BOOST_TEST_REQUIRE(json.has_value());
    BOOST_TEST(*json == R"({"c":true,"d":false,"e":null,"f":null,"g":null,)"
                        R"("h":["x",[]],"i":{},"j":"42"})");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(json_bools_nulls_and_containers_are_written_as_yaml, Tree,
                              documents) {
    auto const document =
        bq::json.read<Tree>(R"({"c":true,"d":null,"e":["x",[]],"f":{},"g":"42"})", interop);
    BOOST_TEST_REQUIRE(document.has_value());
    auto const yaml = interop_write(*document);
    BOOST_TEST_REQUIRE(yaml.has_value());
    BOOST_TEST(*yaml == "c: true\nd: null\ne:\n  - x\n  - []\nf: {}\ng: \"42\"\n");
    auto const back = interop_read<Tree>(*yaml);
    BOOST_TEST_REQUIRE(back.has_value());
    auto const json = json_write(*back);
    BOOST_TEST_REQUIRE(json.has_value());
    BOOST_TEST(*json == R"({"c":true,"d":null,"e":["x",[]],"f":{},"g":"42"})");
}

// The Formats share no number type (ADR 0030): YAML's int and float fail as JSON, JSON's num
// fails as YAML. YAML-only bool tokens fail as JSON too.
BOOST_AUTO_TEST_CASE_TEMPLATE(numbers_and_yaml_only_tokens_are_invalid_in_the_other_format, Tree,
                              documents) {
    for (auto const token : {"1"sv, "-2.5e3"sv, "True"sv, ".inf"sv, "0o17"sv}) {
        auto const document = interop_read<Tree>("a: " + std::string(token));
        BOOST_TEST_REQUIRE(document.has_value());
        auto const json = json_write(*document);
        BOOST_TEST_REQUIRE(!json.has_value(), token);
        BOOST_TEST((json.error().code == bq::format::json::write_errc::invalid_value), token);
        auto const& a = child(*document, "a");
        auto const* const failing = token == "True" ? &a : &child(a, "$bq:t");
        BOOST_TEST(json.error().tree == failing, token);
    }
    for (auto const token : {"1"sv, "-2.5e3"sv, "Infinity"sv}) {
        auto const document = bq::json.read<Tree>(R"({"a":)" + std::string(token) + "}", interop);
        BOOST_TEST_REQUIRE(document.has_value());
        BOOST_TEST(fails_with(*document, bq::format::yaml::write_errc::invalid_value,
                              &child(child(*document, "a"), "$bq:t")),
                   token);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(scalar_tags_are_named_after_tag_expansion, Tree, documents) {
    struct row {
        std::string_view text;
        std::string_view token;
        std::string_view type;
    };
    for (auto const [text, token, type] : {
             row{"!!timestamp 2001-12-14", "2001-12-14", "timestamp"},
             row{"!<tag:yaml.org,2002:int> 42", "42", "int"},
             row{"!<tag:yaml.org,2002:str> 42", "42", ""},
             row{"!Ref x", "x", "!Ref"},
             row{"!<!Ref> x", "x", "!Ref"},
             row{"!<tag:example.com,2000:app/x> y", "y", "!<tag:example.com,2000:app/x>"},
             row{"%TAG !e! tag:example.com,2000:app/\n--- !e!foo x", "x",
                 "!<tag:example.com,2000:app/foo>"},
             row{"%TAG !e! tag:yaml.org,2002:\n--- !e!int 42", "42", "int"},
             row{"%TAG !! tag:example.com,2000:\n--- !!int 42", "42",
                 "!<tag:example.com,2000:int>"},
             row{"%TAG ! tag:example.com,2000:\n--- !Ref x", "x", "!<tag:example.com,2000:Ref>"},
             row{"%TAG !m! !my-\n--- !m!light x", "x", "!my-light"},
             row{"!!int abc", "abc", "int"},
             row{"!Ref 'a b'", "a b", "!Ref"},
         }) {
        auto const expected = type.empty() ? bq::make_tree<Tree>({{bq::self, std::string(token)}})
                                           : typed<Tree>(token, type);
        BOOST_TEST(reads_as(text, expected), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_yaml_org_name_outside_the_repository_reads_verbatim, Tree,
                              documents) {
    auto const verbatim = "!<tag:yaml.org,2002:foo>"sv;
    for (auto const text : {"!!foo x"sv, "!<tag:yaml.org,2002:foo> x"sv,
                            "%TAG !e! tag:yaml.org,2002:\n--- !e!foo x"sv}) {
        BOOST_TEST(reads_as(text, typed<Tree>("x", verbatim)), text);
    }
    BOOST_TEST(
        reads_as("!!foo [x]",
                 bq::make_tree<Tree>({{bq::self, "$bq:[!<tag:yaml.org,2002:foo>]"}, {"", "x"}})));
    BOOST_TEST(reads_as("!!Int 1", typed<Tree>("1", "!<tag:yaml.org,2002:Int>")));
    BOOST_TEST(round_trips<Tree>("a: !!foo x\nb: !!foo {c: d}\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_undeclared_tag_handle_is_a_syntax_error, Tree, documents) {
    auto const result = interop_read<Tree>("a: !e!foo x");
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::yaml::read_errc::syntax));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(key_tags_are_dropped, Tree, documents) {
    BOOST_TEST(reads_as("!Ref a: x\n!<tag:example.com,2000:k> b: y\n",
                        bq::make_tree<Tree>({{"a", "x"}, {"b", "y"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(container_tags_are_in_the_descriptor_qualifier, Tree, documents) {
    BOOST_TEST(reads_as("!GetAtt [a, b]", bq::make_tree<Tree>({
                                              {bq::self, "$bq:[!GetAtt]"},
                                              {"", "a"},
                                              {"", "b"},
                                          })));
    BOOST_TEST(reads_as("!include {a: x}",
                        bq::make_tree<Tree>({{bq::self, "$bq:{!include}"}, {"a", "x"}})));
    BOOST_TEST(reads_as("!!set\n? a\n? b\n", bq::make_tree<Tree>({
                                                 {bq::self, "$bq:{set}"},
                                                 {"a", typed<Tree>("", "null")},
                                                 {"b", typed<Tree>("", "null")},
                                             })));
    BOOST_TEST(
        reads_as("a: !!omap\n  - x: 1\n",
                 bq::make_tree<Tree>(
                     {{"a", {{bq::self, "$bq:[omap]"}, {"", {{"x", typed<Tree>("1", "int")}}}}}})));
    BOOST_TEST(reads_as("- !e {}\n- !e []\n", bq::make_tree<Tree>({
                                                  {bq::self, "$bq:[]"},
                                                  {"", {{bq::self, "$bq:{!e}"}}},
                                                  {"", {{bq::self, "$bq:[!e]"}}},
                                              })));
    BOOST_TEST(reads_as("!<tag:x]&y> [a]",
                        bq::make_tree<Tree>({{bq::self, "$bq:[!<tag:x]&y>]"}, {"", "a"}})));
    BOOST_TEST(reads_as("!<tag:x}&y> {a: b}",
                        bq::make_tree<Tree>({{bq::self, "$bq:{!<tag:x}&y>}"}, {"a", "b"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_values_are_decoded_bytes_or_text_when_not_base64, Tree,
                              documents) {
    BOOST_TEST(reads_as("!!binary aGk=", typed<Tree>("hi", "bin")));
    BOOST_TEST(reads_as(
        "a: !!binary |\n  aG\n  k=\nb: !<tag:yaml.org,2002:binary> aGk\n",
        bq::make_tree<Tree>({{"a", typed<Tree>("hi", "bin")}, {"b", typed<Tree>("hi", "bin")}})));
    BOOST_TEST(reads_as("!!binary @@@", typed<Tree>("@@@", "binary")));
    BOOST_TEST(reads_as("a: !!binary \"foo: bar\"\nb: !!binary |\n  a\\b\n",
                        bq::make_tree<Tree>({{"a", typed<Tree>("foo: bar", "binary")},
                                             {"b", typed<Tree>("a\\b\n", "binary")}})));
    BOOST_TEST(reads_as("a: !!binary \"aG\\x6B=\"\n",
                        bq::make_tree<Tree>({{"a", typed<Tree>("hi", "bin")}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_keys_hold_the_decoded_bytes, Tree, documents) {
    BOOST_TEST(reads_as("? !!binary aGk=\n: x\n!!binary /w==: y\n!!binary '@': z\n",
                        bq::make_tree<Tree>({{"hi", "x"}, {"\xFF", "y"}, {"@", "z"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_with_a_reserved_spelling_is_escaped, Tree, documents) {
    BOOST_TEST(reads_as("!!binary AP8=: v\n!!binary JGJxOv8=: w\n",
                        bq::make_tree<Tree>({{"\x00\xFF"sv, "v"}, {"$$bq:\xFF"sv, "w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(container_tags_are_written_before_the_content, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "$bq:[!GetAtt]"}, {"", "a"}, {"", "b"}}),
                         "!GetAtt\n- a\n- b\n"));
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({{bq::self, "$bq:{set}"}, {"a", typed<Tree>("", "null")}}),
                  "!!set\na:\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({
                             {"a", {{bq::self, "$bq:{!include}"}, {"b", "x"}}},
                             {"c", {{bq::self, "$bq:[omap]"}, {"", {{"x", "y"}}}}},
                             {"d", {{bq::self, "$bq:{!e}"}}},
                             {"e", {{bq::self, "$bq:[!e]"}}},
                             {"f",
                              {{bq::self, "$bq:[]"},
                               {"", {{bq::self, "$bq:{!m}"}, {"g", "h"}}},
                               {"", {{bq::self, "$bq:[!s]"}, {"", "i"}}},
                               {"", {{bq::self, "$bq:{!e}"}}}}},
                         }),
                         "a: !include\n  b: x\nc: !!omap\n  - x: \"y\"\nd: !e {}\ne: !e []\n"
                         "f:\n  - !m\n    g: h\n  - !s\n    - i\n  - !e {}\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "$bq:[!<tag:x]&y>]"}, {"", "a"}}),
                         "!<tag:x]&y>\n- a\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "$bq:{!<tag:x}&y>}"}, {"a", "b"}}),
                         "!<tag:x}&y>\na: b\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(tags_are_written_as_named_without_tag_directives, Tree, documents) {
    for (auto const text : {
             "!Ref x\n"sv,
             "!<tag:example.com,2000:app/x> y\n"sv,
             "!!timestamp \"2001-12-14\"\n"sv,
             "!my-light x\n"sv,
             "! x\n"sv,
         }) {
        auto const document = interop_read<Tree>(text);
        BOOST_TEST_REQUIRE(document.has_value(), text);
        BOOST_TEST(writes_as(*document, text), text);
    }
    auto const expanded =
        interop_read<Tree>("%TAG !e! tag:example.com,2000:app/\n--- !e!foo [!e!bar x]");
    BOOST_TEST_REQUIRE(expanded.has_value());
    BOOST_TEST(writes_as(*expanded, "!<tag:example.com,2000:app/foo>\n"
                                    "- !<tag:example.com,2000:app/bar> x\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bin_bytes_are_written_as_binary, Tree, documents) {
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({{"a", typed<Tree>("hi", "bin")}}), "a: !!binary aGk\n"));
    std::string base64_line;
    for (int i = 0; i < 19; ++i) {
        base64_line += "eHh4";
    }
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", typed<Tree>(std::string(57, 'x'), "bin")}}),
                         "a: !!binary " + base64_line + "\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", typed<Tree>(std::string(58, 'x'), "bin")}}),
                         "a: !!binary |\n  " + base64_line + "\n  eA\n"));
    BOOST_TEST(writes_as(typed<Tree>("\xFF\x01", "bin"), "!!binary /wE\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_text_is_written_as_binary_and_the_text_by_the_string_rules,
                              Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({
                             {"a", typed<Tree>("foo: bar", "binary")},
                             {"b", typed<Tree>("@@@", "binary")},
                             {"c", typed<Tree>("a\\b\n", "binary")},
                         }),
                         "a: !!binary \"foo: bar\"\nb: !!binary \"@@@\"\nc: !!binary |\n  a\\b\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(non_text_untagged_payloads_and_keys_are_written_as_binary, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", "\xFF"},
        {"\xFF\x01", "x"},
        {"\xED\xA0\x80", "y"},
        {"$$bq:\xFF", "z"},
    });
    auto const written = interop_write(tree);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(
        *written ==
        "a: !!binary /w\n? !!binary /wE\n: x\n? !!binary 7aCA\n: \"y\"\n? !!binary JGJxOv8\n: z\n");
    (void)parsed(*written);
    BOOST_TEST(reads_as(*written, bq::make_tree<Tree>({
                                      {"a", typed<Tree>("\xFF", "bin")},
                                      {"\xFF\x01", "x"},
                                      {"\xED\xA0\x80", "y"},
                                      {"$$bq:\xFF", "z"},
                                  })));
    auto const element = interop_write(bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "\xFF"}}));
    BOOST_TEST_REQUIRE(element.has_value());
    BOOST_TEST(*element == "- !!binary /w\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_that_is_text_is_written_as_a_text_key, Tree, documents) {
    auto const document = interop_read<Tree>("? !!binary aGk=\n: x\nhi: y\n");
    BOOST_TEST_REQUIRE(document.has_value());
    BOOST_TEST(writes_as(*document, "hi: x\nhi: \"y\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bad_descriptors_and_attributes_are_invalid_values, Tree, documents) {
    using bq::format::yaml::write_errc;
    auto const first = [](Tree const& tree) -> Tree const* {
        return &std::ranges::begin(tree.children())->second;
    };
    for (auto const descriptor :
         {"$bq:[x"sv, "$bq:{x"sv, "$bq:[]x"sv, "$bq:{}&"sv, "$bq:[bin]"sv, "$bq:{bin}"sv}) {
        auto const leaf = bq::make_tree<Tree>({{"a", std::string(descriptor)}});
        BOOST_TEST(fails_with(leaf, write_errc::invalid_value, first(leaf)), descriptor);
        auto const parent =
            bq::make_tree<Tree>({{"a", {{bq::self, std::string(descriptor)}, {"b", "c"}}}});
        BOOST_TEST(fails_with(parent, write_errc::invalid_value, first(parent)), descriptor);
    }
    auto const keyed_element = bq::make_tree<Tree>({{bq::self, "$bq:[!s]"}, {"k", "x"}});
    BOOST_TEST(fails_with(keyed_element, write_errc::invalid_value, first(keyed_element)));
    auto const marked_scalar = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"$bq:t", "int"}});
    BOOST_TEST(fails_with(marked_scalar, write_errc::invalid_value, &marked_scalar));
    auto const typed_mapping = bq::make_tree<Tree>({{"a", "x"}, {"$bq:t", "int"}});
    BOOST_TEST(
        fails_with(typed_mapping, write_errc::invalid_value,
                   &std::ranges::next(std::ranges::begin(typed_mapping.children()))->second));
    auto const typed_sequence =
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", "x"}, {"$bq:t", "int"}});
    BOOST_TEST(
        fails_with(typed_sequence, write_errc::invalid_value,
                   &std::ranges::next(std::ranges::begin(typed_sequence.children()))->second));
    auto const nested_attribute =
        bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:t", {{bq::self, "int"}, {"k", "v"}}}});
    BOOST_TEST(fails_with(nested_attribute, write_errc::invalid_value, first(nested_attribute)));
    auto const binary_attribute = bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:t", "\xFF"}});
    BOOST_TEST(fails_with(binary_attribute, write_errc::invalid_value, first(binary_attribute)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_extension_attribute_is_invalid, Tree, documents) {
    using bq::format::yaml::write_errc;
    auto const tagged = bq::make_tree<Tree>({{bq::self, "0"}, {"$bq:x", "0"}});
    BOOST_TEST(fails_with(tagged, write_errc::invalid_value,
                          &std::ranges::begin(tagged.children())->second));
    auto const typed = bq::make_tree<Tree>({{bq::self, "1"}, {"$bq:t", "int"}, {"$bq:x", "1"}});
    BOOST_TEST(fails_with(typed, write_errc::invalid_value,
                          &std::ranges::next(std::ranges::begin(typed.children()))->second));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_and_tags_are_invalid_values_as_json, Tree, documents) {
    for (auto const text :
         {"a: !!binary aGk="sv, "a: !!binary '@'"sv, "a: !Ref x"sv, "a: !!timestamp 2001-12-14"sv,
          "a: !GetAtt [x]"sv, "a: !!set {x}"sv, "a: !e {}"sv}) {
        auto const document = interop_read<Tree>(text);
        BOOST_TEST_REQUIRE(document.has_value(), text);
        auto const json = json_write(*document);
        BOOST_TEST_REQUIRE(!json.has_value(), text);
        BOOST_TEST((json.error().code == bq::format::json::write_errc::invalid_value), text);
        auto const& a = child(*document, "a");
        bool const container = text.contains('[') || text.contains('{');
        auto const* const failing = container ? &a : &child(a, "$bq:t");
        BOOST_TEST(json.error().tree == failing, text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(anchors_stay_on_the_node_they_label_used_or_not, Tree, documents) {
    BOOST_TEST(reads_as("a: &p 8080\nb: &s !!omap [x]\nc: &base {d: x}\ne: &n\nf: &q x\n"
                        "g: &m {}\nh: !Ref &t y\ni: !include &i {j: k}\nl: &a&b [z]\n",
                        bq::make_tree<Tree>({
                            {"a", {{bq::self, "8080"}, {"$bq:t", "int"}, {"$bq:a", "p"}}},
                            {"b", {{bq::self, "$bq:[omap]&s"}, {"", "x"}}},
                            {"c", {{bq::self, "$bq:{}&base"}, {"d", "x"}}},
                            {"e", {{bq::self, ""}, {"$bq:t", "null"}, {"$bq:a", "n"}}},
                            {"f", {{bq::self, "x"}, {"$bq:a", "q"}}},
                            {"g", {{bq::self, "$bq:{}&m"}}},
                            {"h", {{bq::self, "y"}, {"$bq:t", "!Ref"}, {"$bq:a", "t"}}},
                            {"i", {{bq::self, "$bq:{!include}&i"}, {"j", "k"}}},
                            {"l", {{bq::self, "$bq:[]&a&b"}, {"", "z"}}},
                        })));
    BOOST_TEST(reads_as("&r [&s $bq:x]",
                        bq::make_tree<Tree>({{bq::self, "$bq:[]&r"},
                                             {"", {{bq::self, "$$bq:x"}, {"$bq:a", "s"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(aliases_are_leaves_and_key_aliases_are_keys, Tree, documents) {
    BOOST_TEST(reads_as("a: &x 1\nb: *x\n*x : c\nd: [*x, *x : e]\n",
                        bq::make_tree<Tree>({
                            {"a", {{bq::self, "1"}, {"$bq:t", "int"}, {"$bq:a", "x"}}},
                            {"b", "$bq:*x"},
                            {"$bq:*x", "c"},
                            {"d", {{bq::self, "$bq:[]"}, {"", "$bq:*x"}, {"", {{"$bq:*x", "e"}}}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merge_keys_are_kept_with_the_value_as_read, Tree, documents) {
    BOOST_TEST(reads_as(
        "b: &b {a: 1}\nm:\n  <<: *b\n  !!merge <<: {c: x}\n  <<: [*b, {d: y}]\n  \"<<\": z\n"
        "  !!str <<: w\n  <<: 1\n",
        bq::make_tree<Tree>({
            {"b", {{bq::self, "$bq:{}&b"}, {"a", typed<Tree>("1", "int")}}},
            {"m",
             {
                 {"$bq:<<", "$bq:*b"},
                 {"$bq:<<", {{"c", "x"}}},
                 {"$bq:<<", {{bq::self, "$bq:[]"}, {"", "$bq:*b"}, {"", {{"d", "y"}}}}},
                 {"<<", "z"},
                 {"<<", "w"},
                 {"$bq:<<", typed<Tree>("1", "int")},
             }},
        })));
    BOOST_TEST(
        reads_as("[<<: x]", bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", {{"$bq:<<", "x"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_needs_a_preceding_anchor_outside_its_node, Tree, documents) {
    auto const fails_at = [](std::string_view text, bq::format::yaml::read_errc errc,
                             std::size_t offset, std::size_t line, std::size_t column) {
        auto const result = interop_read<Tree>(text);
        if (result.has_value()) {
            return false;
        }
        BOOST_TEST_MESSAGE(text << ": error " << result.error().code.message() << " at "
                                << result.error().offset);
        return result.error() == bq::format::yaml::read_error{{errc, offset}, line, column};
    };
    using bq::format::yaml::read_errc;
    BOOST_TEST(fails_at("a: *x\n", read_errc::unknown_anchor, 3, 1, 4));
    BOOST_TEST(fails_at("a: b\n*x : v\n", read_errc::unknown_anchor, 5, 2, 1));
    BOOST_TEST(fails_at("- *x\n- &x a\n", read_errc::unknown_anchor, 2, 1, 3));
    BOOST_TEST(fails_at("a: &x [*x]\n", read_errc::recursive_alias, 7, 1, 8));
    BOOST_TEST(fails_at("&x {a: {b: *x}}", read_errc::recursive_alias, 11, 1, 12));
    BOOST_TEST(fails_at("&x\na:\n  *x : b\n", read_errc::recursive_alias, 8, 3, 3));
    BOOST_TEST(fails_at("- &x a\n- &x [*x]\n", read_errc::recursive_alias, 13, 2, 7));
    BOOST_TEST(fails_at("&k a: v\n", read_errc::unsupported_key, 0, 1, 1));
    BOOST_TEST(reads_as(
        "&x [&x a, *x]",
        bq::make_tree<Tree>(
            {{bq::self, "$bq:[]&x"}, {"", {{bq::self, "a"}, {"$bq:a", "x"}}}, {"", "$bq:*x"}})));
    BOOST_TEST(interop_read<Tree>("- &x [a]\n- *x\n").has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(anchors_aliases_and_merge_keys_are_written_with_their_names, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{bq::self, "8080"}, {"$bq:t", "int"}, {"$bq:a", "p"}}},
        {"b", {{bq::self, "$bq:{}&base"}, {"c", "x"}}},
        {"d", {{bq::self, "$bq:[omap]&s"}, {"", "x"}}},
        {"e", "$bq:*base"},
        {"$bq:*p", "v"},
        {"f", {{"$bq:<<", "$bq:*base"}, {"<<", "z"}}},
        {"g", {{bq::self, ""}, {"$bq:t", "null"}, {"$bq:a", "n"}}},
        {"h", {{bq::self, "x"}, {"$bq:t", "!Ref"}, {"$bq:a", "t"}}},
        {"i", {{bq::self, "$bq:{}&e"}}},
        {"j", {{bq::self, "$bq:[!e]&q"}}},
        {"k",
         {{bq::self, "$bq:[]"},
          {"", {{bq::self, "$bq:{}&m"}, {"l", "x"}}},
          {"", "$bq:*m"},
          {"", {{bq::self, ""}, {"$bq:t", "null"}, {"$bq:a", "o"}}}}},
        {"m", {{bq::self, "hi"}, {"$bq:t", "bin"}, {"$bq:a", "bb"}}},
        {"$bq:<<", {{bq::self, "$bq:[]"}, {"", "$bq:*base"}, {"", {{"n", "o"}}}}},
        {"q", {{bq::self, "s"}, {"$bq:a", "a&b:c"}}},
        {"$bq:*a&b:c", "r"},
    });
    BOOST_TEST(writes_as(tree, "a: &p 8080\nb: &base\n  c: x\nd: &s !!omap\n  - x\ne: *base\n"
                               "*p : v\nf:\n  <<: *base\n  \"<<\": z\ng: &n\nh: &t !Ref x\n"
                               "i: &e {}\nj: &q !e []\nk:\n  - &m\n    l: x\n  - *m\n  - &o\n"
                               "m: &bb !!binary aGk\n<<:\n  - *base\n  - \"n\": o\nq: &a&b:c s\n"
                               "*a&b:c : r\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "$bq:{}&r"}, {"a", "b"}}), "&r\na: b\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "$bq:[]&r"}, {"", "a"}}), "&r\n- a\n"));
    BOOST_TEST(writes_as(
        bq::make_tree<Tree>(
            {{bq::self, "$bq:[]&r"}, {"", {{bq::self, "a"}, {"$bq:a", "r"}}}, {"", "$bq:*r"}}),
        "&r\n- &r a\n- *r\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:a", "r"}}), "&r x\n"));
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{bq::self, ""}, {"$bq:t", "null"}, {"$bq:a", "r"}}),
                         "&r !!null \"\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(references_round_trip_through_a_document, Tree, documents) {
    for (auto const text : {
             "a: &x 1\nb: &unused [2]\nc: *x\n"sv,
             "- &x a\n- *x\n- &x b\n- *x\n- &x {c: d}\n- *x\n"sv,
             "base: &b {a: 1, b: 2}\nm:\n  <<: *b\n  b: 3\n"sv,
             "b: &b {a: 1}\nc: &c [{d: 2}]\nm: {<<: [*b, {e: 3}], !!merge <<: *c, \"<<\": f}\n"sv,
             "a: &x 1\n*x : k\nm: {*x : v}\n"sv,
             "a: &x&y:z [1]\nb: *x&y:z\n"sv,
             "a: !GetAtt &g [x, y]\nb: &s !Ref s\nc: &bin !!binary aGk=\nd: *g\n"sv,
             "<<: 1\n"sv,
         }) {
        BOOST_TEST(round_trips<Tree>(text), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bad_anchors_and_unresolved_aliases_are_invalid_values, Tree,
                              documents) {
    using bq::format::yaml::write_errc;
    auto const first = [](Tree const& tree) -> Tree const* {
        return &std::ranges::begin(tree.children())->second;
    };
    for (auto const name : {"a b"sv, "a,b"sv, "a[b"sv, "a]"sv, "{a"sv, "a}"sv, "a\tb"sv, "\xFF"sv,
                            "a\x01"sv, "a\x7F"sv, "\xC2\x85"sv, "\xEF\xBB\xBF"sv}) {
        auto const scalar = bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:a", std::string(name)}});
        BOOST_TEST(fails_with(scalar, write_errc::invalid_value, first(scalar)), name);
        // In a descriptor, the qualifier runs to the last closing bracket of its kind.
        if (!name.ends_with('}')) {
            auto const mapping = bq::make_tree<Tree>(
                {{"a", {{bq::self, "$bq:{}&" + std::string(name)}, {"b", "c"}}}});
            BOOST_TEST(fails_with(mapping, write_errc::invalid_value, first(mapping)), name);
        }
        if (!name.ends_with(']')) {
            auto const sequence =
                bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]&" + std::string(name)}}}});
            BOOST_TEST(fails_with(sequence, write_errc::invalid_value, first(sequence)), name);
        }
    }
    auto const no_anchor = bq::make_tree<Tree>({{"a", "$bq:*x"}});
    BOOST_TEST(fails_with(no_anchor, write_errc::invalid_value, first(no_anchor)));
    auto const later_anchor =
        bq::make_tree<Tree>({{"a", "$bq:*x"}, {"b", {{bq::self, "x"}, {"$bq:a", "x"}}}});
    BOOST_TEST(fails_with(later_anchor, write_errc::invalid_value, first(later_anchor)));
    auto const key_alias = bq::make_tree<Tree>({{"$bq:*x", "v"}});
    BOOST_TEST(fails_with(key_alias, write_errc::invalid_value, first(key_alias)));
    auto const ancestor =
        bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]&x"}, {"", {{"b", "$bq:*x"}}}}}});
    auto const& element = std::ranges::begin(first(ancestor)->children())->second;
    BOOST_TEST(fails_with(ancestor, write_errc::invalid_value,
                          &std::ranges::begin(element.children())->second));
    auto const key_ancestor = bq::make_tree<Tree>({{bq::self, "$bq:{}&x"}, {"$bq:*x", "v"}});
    BOOST_TEST(fails_with(key_ancestor, write_errc::invalid_value, first(key_ancestor)));
    auto const redefined = bq::make_tree<Tree>({
        {"a", {{bq::self, "$bq:[]&x"}, {"", {{bq::self, "y"}, {"$bq:a", "x"}}}, {"", "$bq:*x"}}},
    });
    BOOST_TEST(interop_write(redefined).has_value());
    for (auto const merge : {"$bq:*nowhere"sv, "x"sv, ""sv}) {
        BOOST_TEST(interop_write(bq::make_tree<Tree>({{"m", {{"$bq:<<", std::string(merge)}}}}))
                           .has_value() == (merge != "$bq:*nowhere"),
                   merge);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(references_are_invalid_values_as_json, Tree, documents) {
    for (auto const text :
         {"a: &x 1\n"sv, "a: &x [1]\n"sv, "a: &x {b: c}\n"sv, "a: {<<: {b: c}}\n"sv}) {
        auto const document = interop_read<Tree>(text);
        BOOST_TEST_REQUIRE(document.has_value(), text);
        auto const json = json_write(*document);
        BOOST_TEST_REQUIRE(!json.has_value(), text);
        BOOST_TEST((json.error().code == bq::format::json::write_errc::invalid_value), text);
        auto const& a = std::ranges::begin(document->children())->second;
        auto const* const failing = text.contains("<<") ? &std::ranges::begin(a.children())->second
                                    : text == "a: &x 1\n" ? &child(a, "$bq:a")
                                                          : &a;
        BOOST_TEST(json.error().tree == failing, text);
    }
    for (auto const text : {"x: &x 1\na: *x\n"sv, "x: &x 1\n*x : b\n"sv}) {
        auto const document = interop_read<Tree>(text);
        BOOST_TEST_REQUIRE(document.has_value(), text);
        auto copy = *document;
        auto& x = std::ranges::begin(copy.children())->second;
        x.children().clear();
        auto const json = json_write(copy);
        BOOST_TEST_REQUIRE(!json.has_value(), text);
        BOOST_TEST((json.error().code == bq::format::json::write_errc::invalid_value), text);
        BOOST_TEST(json.error().tree ==
                       &std::ranges::next(std::ranges::begin(copy.children()))->second,
                   text);
    }
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text =
        "a key too long for the small string buffer: [1, a long text payload here]\n"sv;
    std::pmr::monotonic_buffer_resource arena;
    bq::test::switchable_resource failing(true);
    std::optional<bq::test::pmr_doc> result;
    {
        bq::test::default_resource_scope scope(&failing);
        std::pmr::polymorphic_allocator<> const allocator(&arena);
        result = bq::yaml.read<bq::test::pmr_doc>(text, interop, {}, allocator).value();
        BOOST_TEST((bq::yaml.read<bq::test::pmr_doc>(text, interop, allocator).value() == *result));
    }
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [key, list] = *result->children().begin();
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(list.get_allocator().resource() == &arena);
    BOOST_TEST((*result == bq::make_tree<bq::test::pmr_doc>({
                               {"a key too long for the small string buffer",
                                {{bq::self, "$bq:[]"},
                                 {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                 {bq::append(""sv), "a long text payload here"}}},
                           })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(limits_apply_to_interop_reading, Tree, documents) {
    auto const fails = [](std::string_view text, bq::format::yaml::read_options options,
                          bq::format::yaml::read_error expected) {
        auto const result = bq::yaml.read<Tree>(text, interop, options);
        return !result.has_value() && result.error() == expected;
    };
    BOOST_TEST(bq::yaml.read<Tree>("[1]", interop, {.max_entries = 3}).has_value());
    BOOST_TEST(
        fails("[1]", {.max_entries = 2}, {{bq::format::yaml::read_errc::entry_limit, 1}, 1, 2}));
    BOOST_TEST(
        fails("[[x]]", {.max_depth = 1}, {{bq::format::yaml::read_errc::depth_limit, 1}, 1, 2}));
}

BOOST_AUTO_TEST_SUITE_END()
