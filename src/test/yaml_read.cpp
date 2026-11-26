#include <bq/doc.hpp>
#include <bq/format/json/write.hpp>
#include <bq/format/yaml/read.hpp>
#include <bq/format/yaml/write.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

using errc = bq::yaml::read_errc;

template <class Tree>
bool reads_as(std::string_view text, Tree const& expected, bq::yaml::read_options options = {}) {
    auto const result = bq::yaml::read<Tree>(text, options);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails at " << result.error().offset);
        return false;
    }
    return *result == expected;
}

template <class Tree>
bool fails_at(std::string_view text, errc expected, std::size_t offset, std::size_t line,
              std::size_t column, bq::yaml::read_options options = {}) {
    auto const result = bq::yaml::read<Tree>(text, options);
    if (result.has_value()) {
        return false;
    }
    auto const& error = result.error();
    BOOST_TEST_MESSAGE("error " << error.code.message() << " at " << error.offset << " "
                                << error.line << ":" << error.column);
    return error == bq::yaml::read_error{{expected, offset}, line, column};
}

template <class Tree>
std::string yaml_text(Tree const& tree) {
    std::string text;
    BOOST_TEST_REQUIRE(bq::yaml::write(tree, std::ranges::subrange(std::back_inserter(text),
                                                                   std::unreachable_sentinel))
                           .has_value());
    return text;
}

template <class Tree>
std::string json_text(Tree const& tree, std::size_t indent = 0) {
    std::string text;
    BOOST_TEST_REQUIRE(
        bq::json::write(tree,
                        std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel),
                        {.indent = indent})
            .has_value());
    return text;
}

template <class Tree>
Tree text_document() {
    auto const long_text = std::string(16384, 'a');
    return bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {bq::append("item"sv), "true"},
        {bq::append("item"sv), "null"},
        {bq::append(""sv), "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9 \xE2\x80\xA8 \xEF\xBB\xBF"},
        {"empty"},
        {"", "empty key"},
        {"lines", "one\ntwo\n"},
        {"long", std::string_view(long_text)},
        {"wrapped", std::string(300, 'w') + " " + std::string(100, 'x')},
        {std::string(1100, 'k'), "long key"},
        {"pairs", {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    });
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_read)

BOOST_AUTO_TEST_CASE_TEMPLATE(a_block_mapping_is_named_entries_in_input_order, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append("item"sv), "1"},
        {"server", {{"port", "8080"}}},
        {bq::append("item"sv), "2"},
    });
    BOOST_TEST(reads_as("item: 1\nserver:\n  port: 8080\nitem: 2\n", expected));
    BOOST_TEST(reads_as("{item: 1, server: {port: 8080}, item: 2}", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(sequence_elements_are_entries_with_empty_keys, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append(""sv), "a"},
        {bq::append(""sv), {{bq::append(""sv), "b"}, {bq::append(""sv), "c"}}},
        {bq::append(""sv), {{"k", "v"}}},
    });
    BOOST_TEST(reads_as("- a\n- - b\n  - c\n- k: v\n", expected));
    BOOST_TEST(reads_as("[a, [b, c], {k: v}]", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_scalar_is_the_root_payload, Tree, documents) {
    BOOST_TEST(reads_as("barraquito\n", bq::make_tree<Tree>({{bq::self, "barraquito"}})));
    BOOST_TEST(reads_as("--- barraquito\n...\n", bq::make_tree<Tree>({{bq::self, "barraquito"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(scalars_in_every_style_are_their_text, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {"plain", "a b"},
        {"single", "it's"},
        {"double", "a\tb\xE2\x80\xA8\xC3\xA9"},
        {"literal", "one\ntwo\n"},
        {"stripped", "one\ntwo"},
        {"folded", "one two\n"},
        {"multi line", "a b"},
    });
    BOOST_TEST(reads_as("plain: a b\n"
                        "single: 'it''s'\n"
                        "double: \"a\\tb\\L\\u00e9\"\n"
                        "literal: |\n  one\n  two\n"
                        "stripped: |-\n  one\n  two\n"
                        "folded: >\n  one\n  two\n"
                        "\"multi line\": a\n  b\n",
                        expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(core_types_fold_into_text, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {bq::append(""sv), "42"},
        {bq::append(""sv), "true"},
        {bq::append(""sv), "null"},
        {bq::append(""sv), "~"},
        {bq::append(""sv), "0x1F"},
        {bq::append(""sv), ".inf"},
        {bq::append(""sv), "yes"},
        {bq::append(""sv), "-1.5e3"},
    });
    BOOST_TEST(reads_as("[42, true, null, ~, 0x1F, .inf, yes, -1.5e3]", expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_plain_scalar_is_an_empty_payload, Tree, documents) {
    BOOST_TEST(reads_as("a:\nb: ''\n", bq::make_tree<Tree>({{"a"}, {"b"}})));
    BOOST_TEST(reads_as("-\n- a\n", bq::make_tree<Tree>({
                                        {bq::append(""sv)},
                                        {bq::append(""sv), "a"},
                                    })));
    BOOST_TEST(reads_as("{a, b: c}", bq::make_tree<Tree>({{"a"}, {"b", "c"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_stream_is_an_empty_document, Tree, documents) {
    for (auto const text : {""sv, "   \n\n"sv, "# comment\n"sv, "---\n"sv, "--- \n...\n"sv,
                            "\"\"\n"sv, "{}"sv, "[]"sv, "~"sv}) {
        BOOST_TEST(reads_as(text, text == "~" ? bq::make_tree<Tree>({{bq::self, "~"}}) : Tree()),
                   text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_second_document_is_an_error, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a\n---\nb\n", errc::multiple_documents, 2, 2, 1));
    BOOST_TEST(fails_at<Tree>("--- a\n--- b\n", errc::multiple_documents, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("a: 1\n...\n---\nb: 2\n", errc::multiple_documents, 9, 3, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(scalar_keys_of_any_type_are_text_keys, Tree, documents) {
    auto const expected = bq::make_tree<Tree>({
        {"200", "a"},
        {"true", "b"},
        {"null", "c"},
        {"~", "d"},
        {"", "e"},
        {"quoted key", "f"},
        {"explicit", "g"},
    });
    BOOST_TEST(reads_as("200: a\ntrue: b\nnull: c\n~: d\n'': e\n\"quoted key\": f\n"
                        "? explicit\n: g\n",
                        expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_flow_pair_in_a_sequence_is_a_one_member_mapping, Tree, documents) {
    BOOST_TEST(reads_as("[a: b, c, ? d : e]", bq::make_tree<Tree>({
                                                  {bq::append(""sv), {{"a", "b"}}},
                                                  {bq::append(""sv), "c"},
                                                  {bq::append(""sv), {{"d", "e"}}},
                                              })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(mapping_and_sequence_keys_are_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("? [a]\n: b\n", errc::unsupported_key, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("? {a: 1}\n: b\n", errc::unsupported_key, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("{[a]: b}", errc::unsupported_key, 1, 1, 2));
    BOOST_TEST(fails_at<Tree>("[[a]: b]", errc::unsupported_key, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>("[a]: b", errc::unsupported_key, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("{a: 1}: x", errc::unsupported_key, 8, 1, 9));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_anchor_on_a_key_is_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("&k name: v\n", errc::unsupported_key, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("a: 1\nb:\n  &k c: v\n", errc::unsupported_key, 10, 3, 3));
    BOOST_TEST(fails_at<Tree>("[&k a: b]", errc::unsupported_key, 1, 1, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_anchor_on_a_value_is_dropped, Tree, documents) {
    BOOST_TEST(reads_as("a: &x b\nc: &y [d]\n", bq::make_tree<Tree>({
                                                    {"a", "b"},
                                                    {"c", {{bq::append(""sv), "d"}}},
                                                })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_alias_is_a_copy_of_its_anchored_node, Tree, documents) {
    BOOST_TEST(reads_as("a: &x b\nc: *x\n", bq::make_tree<Tree>({{"a", "b"}, {"c", "b"}})));
    BOOST_TEST(reads_as("- &x b\n- *x\n",
                        bq::make_tree<Tree>({{bq::append(""sv), "b"}, {bq::append(""sv), "b"}})));
    auto const mapping = bq::make_tree<Tree>({{"k", "v"}});
    BOOST_TEST(reads_as("base: &b {k: v}\nuse: *b\n",
                        bq::make_tree<Tree>({{"base", mapping}, {"use", mapping}})));
    auto const sequence = bq::make_tree<Tree>({{bq::append(""sv), "1"}, {bq::append(""sv), "2"}});
    BOOST_TEST(
        reads_as("s: &s [1, 2]\nt: *s\n", bq::make_tree<Tree>({{"s", sequence}, {"t", sequence}})));
    BOOST_TEST(
        reads_as("a: &x !!binary aGk\nb: *x\n", bq::make_tree<Tree>({{"a", "hi"}, {"b", "hi"}})));
    BOOST_TEST(
        reads_as("a: &x {$b64: aGk}\nb: *x\n", bq::make_tree<Tree>({{"a", "hi"}, {"b", "hi"}})));
    BOOST_TEST(reads_as("a: &x\nb: *x\n", bq::make_tree<Tree>({{"a"}, {"b"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_as_a_marker_value_is_read_as_a_key, Tree, documents) {
    BOOST_TEST(reads_as("a: &x AAEC\nb: {$b64: *x}\n",
                        bq::make_tree<Tree>({{"a", "AAEC"}, {"b", {{"$b64", "AAEC"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_refers_to_the_closest_preceding_anchor, Tree, documents) {
    BOOST_TEST(reads_as("- &a 1\n- *a\n- &a [2]\n- *a\n",
                        bq::make_tree<Tree>({
                            {bq::append(""sv), "1"},
                            {bq::append(""sv), "1"},
                            {bq::append(""sv), {{bq::append(""sv), "2"}}},
                            {bq::append(""sv), {{bq::append(""sv), "2"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_anchor_redefined_inside_its_container_is_found, Tree, documents) {
    BOOST_TEST(reads_as("&a [&a x, *a]\n", bq::make_tree<Tree>({
                                               {bq::append(""sv), "x"},
                                               {bq::append(""sv), "x"},
                                           })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_copy_holds_the_aliases_and_merges_of_its_node_applied, Tree,
                              documents) {
    auto const merged = bq::make_tree<Tree>({{"k", "1"}, {"l", "1"}});
    BOOST_TEST(reads_as("a: &a 1\nb: &b {<<: {k: *a}, l: *a}\nc: *b\n",
                        bq::make_tree<Tree>({{"a", "1"}, {"b", merged}, {"c", merged}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_alias_is_the_text_of_its_scalar, Tree, documents) {
    BOOST_TEST(reads_as("a: &x k\n*x : v\n", bq::make_tree<Tree>({{"a", "k"}, {"k", "v"}})));
    BOOST_TEST(reads_as("- &x k\n- {*x : v}\n", bq::make_tree<Tree>({
                                                    {bq::append(""sv), "k"},
                                                    {bq::append(""sv), {{"k", "v"}}},
                                                })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_alias_to_a_mapping_or_sequence_is_unsupported, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("a: &x {}\n*x : v\n", errc::unsupported_key, 9, 2, 1));
    BOOST_TEST(fails_at<Tree>("a: &x [b]\n*x : v\n", errc::unsupported_key, 10, 2, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_without_a_preceding_anchor_is_unknown, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a: *x\n", errc::unknown_anchor, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("a: *x\nb: &x c\n", errc::unknown_anchor, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("a: 1\n*x : v\n", errc::unknown_anchor, 5, 2, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_inside_its_anchored_node_is_recursive, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a: &x [*x]\n", errc::recursive_alias, 7, 1, 8));
    BOOST_TEST(fails_at<Tree>("&x {a: {b: *x}}\n", errc::recursive_alias, 11, 1, 12));
    BOOST_TEST(fails_at<Tree>("- &x [1]\n- &x\n  - *x\n", errc::recursive_alias, 18, 3, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_merge_key_adds_the_entries_of_its_mappings, Tree, documents) {
    auto const base = bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}});
    BOOST_TEST(reads_as(
        "base: &b {a: 1, b: 2}\nx:\n  <<: *b\n  c: 3\n",
        bq::make_tree<Tree>({{"base", base}, {"x", {{"a", "1"}, {"b", "2"}, {"c", "3"}}}})));
    BOOST_TEST(
        reads_as("x: {<<: {a: 1}, c: 3}", bq::make_tree<Tree>({{"x", {{"a", "1"}, {"c", "3"}}}})));
    BOOST_TEST(reads_as("<<: {a: 1}\nb: 2\n", bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}})));
    BOOST_TEST(reads_as("!!merge <<: {a: 1}\n", bq::make_tree<Tree>({{"a", "1"}})));
    BOOST_TEST(reads_as("[<<: {a: 1}]", bq::make_tree<Tree>({{bq::append(""sv), {{"a", "1"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_merge_key_takes_a_sequence_of_mappings, Tree, documents) {
    BOOST_TEST(reads_as("p: &p {a: 1}\nq: &q {a: 2, b: 2}\nx: {<<: [*p, *q, {c: 3}]}\n",
                        bq::make_tree<Tree>({
                            {"p", {{"a", "1"}}},
                            {"q", {{"a", "2"}, {"b", "2"}}},
                            {"x", {{"a", "1"}, {"b", "2"}, {"c", "3"}}},
                        })));
    BOOST_TEST(
        reads_as("s: &s [{a: 1}, {b: 2}]\nx: {<<: *s}\n",
                 bq::make_tree<Tree>({
                     {"s", {{bq::append(""sv), {{"a", "1"}}}, {bq::append(""sv), {{"b", "2"}}}}},
                     {"x", {{"a", "1"}, {"b", "2"}}},
                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merges_chain_through_anchored_mappings, Tree, documents) {
    BOOST_TEST(reads_as("a: &a {k: 1}\nb: &b {<<: *a, l: 2}\nc: {<<: *b, m: 3}\n",
                        bq::make_tree<Tree>({
                            {"a", {{"k", "1"}}},
                            {"b", {{"k", "1"}, {"l", "2"}}},
                            {"c", {{"k", "1"}, {"l", "2"}, {"m", "3"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(written_keys_win_and_merged_entries_take_the_merge_key_position, Tree,
                              documents) {
    auto const base = bq::make_tree<Tree>({{"a", "1"}, {"b", "2"}});
    BOOST_TEST(reads_as("base: &b {a: 1, b: 2}\nx: {c: 3, b: 9, <<: *b, d: 4}\n",
                        bq::make_tree<Tree>({
                            {"base", base},
                            {"x", {{"c", "3"}, {"b", "9"}, {"a", "1"}, {"d", "4"}}},
                        })));
    BOOST_TEST(reads_as("base: &b {a: 1, b: 2}\nx: {<<: *b, b: 9}\n",
                        bq::make_tree<Tree>({{"base", base}, {"x", {{"a", "1"}, {"b", "9"}}}})));
    BOOST_TEST(reads_as(
        "x: {a: 1, a: 2, <<: {a: 3}}",
        bq::make_tree<Tree>({{"x", {{bq::append("a"sv), "1"}, {bq::append("a"sv), "2"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(between_merged_entries_the_first_wins, Tree, documents) {
    BOOST_TEST(reads_as("x: {<<: {a: 1}, b: 2, <<: {a: 3, c: 4}}",
                        bq::make_tree<Tree>({{"x", {{"a", "1"}, {"b", "2"}, {"c", "4"}}}})));
    BOOST_TEST(reads_as("x: {<<: [{a: 1}, {a: 2, b: 2}]}",
                        bq::make_tree<Tree>({{"x", {{"a", "1"}, {"b", "2"}}}})));
    BOOST_TEST(reads_as("x: {<<: {a: 1, a: 2}}", bq::make_tree<Tree>({{"x", {{"a", "1"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_merge_value_with_its_own_merge_key_is_merged_first, Tree,
                              documents) {
    auto const flat = bq::make_tree<Tree>({{"x", {{"a", "1"}, {"b", "2"}, {"c", "3"}}}});
    BOOST_TEST(reads_as("x: {<<: {<<: {a: 1}, b: 2}, c: 3}", flat));
    BOOST_TEST(reads_as("x: {<<: [{<<: {a: 1}, b: 2}, {c: 3}]}", flat));
    BOOST_TEST(reads_as("x: {<<: {<<: {<<: {a: 1}}, b: 2}, c: 3}", flat));
    BOOST_TEST(reads_as(
        "p: &p {a: 1}\nx: {<<: {<<: *p, b: 2}, c: 3}\n",
        bq::make_tree<Tree>({{"p", {{"a", "1"}}}, {"x", {{"a", "1"}, {"b", "2"}, {"c", "3"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_written_in_a_merge_value_wins_over_the_key_it_merges, Tree,
                              documents) {
    BOOST_TEST(reads_as("x: {<<: {<<: {a: 1}, a: 2}, b: 3}",
                        bq::make_tree<Tree>({{"x", {{"a", "2"}, {"b", "3"}}}})));
    BOOST_TEST(reads_as("x: {<<: {a: 2, <<: {a: 1, c: 4}}, b: 3}",
                        bq::make_tree<Tree>({{"x", {{"a", "2"}, {"c", "4"}, {"b", "3"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(sibling_merge_keys_each_with_a_nested_merge_keep_their_positions,
                              Tree, documents) {
    BOOST_TEST(
        reads_as("x: {<<: {<<: {a: 1}, b: 2}, c: 3, <<: {<<: {d: 4, a: 9}, e: 5}}",
                 bq::make_tree<Tree>(
                     {{"x", {{"a", "1"}, {"b", "2"}, {"c", "3"}, {"d", "4"}, {"e", "5"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_invalid_merge_in_a_merge_value_is_at_the_inner_merge_key, Tree,
                              documents) {
    BOOST_TEST(fails_at<Tree>("{<<: {<<: 1}}", errc::invalid_merge, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("x: {<<: [{a: 1}, {<<: x}]}", errc::invalid_merge, 18, 1, 19));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_limit_in_a_nested_merge_value_is_at_the_innermost_merge_key, Tree,
                              documents) {
    auto const merged = "b: {<<: {<<: {k: 1, l: 2}}}"sv;
    BOOST_TEST(fails_at<Tree>(merged, errc::entry_limit, 9, 1, 10, {.max_entries = 3}));
    BOOST_TEST(bq::yaml::read<Tree>(merged, {.max_entries = 4}).has_value());
    auto const copied = "a: &a [[x]]\nb: {<<: {<<: {k: *a}}}\n"sv;
    BOOST_TEST(fails_at<Tree>(copied, errc::depth_limit, 21, 2, 10, {.max_depth = 5}));
    BOOST_TEST(bq::yaml::read<Tree>(copied, {.max_depth = 6}).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_depth_limit_in_a_nested_merge_value_is_at_the_mapping, Tree,
                              documents) {
    auto const deep = "b: {<<: {<<: {k: {l: 1}}}}"sv;
    BOOST_TEST(fails_at<Tree>(deep, errc::depth_limit, 17, 1, 18, {.max_depth = 4}));
    BOOST_TEST(bq::yaml::read<Tree>(deep, {.max_depth = 5}).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_mappings_and_sequences_are_empty_merges, Tree, documents) {
    BOOST_TEST(reads_as("x: {<<: {}, a: 1}", bq::make_tree<Tree>({{"x", {{"a", "1"}}}})));
    BOOST_TEST(reads_as("x: {<<: [], a: 1}", bq::make_tree<Tree>({{"x", {{"a", "1"}}}})));
    BOOST_TEST(reads_as("e: &e {}\nf: &f []\nx: {<<: [*e], <<: *f}\n",
                        bq::make_tree<Tree>({{"e"}, {"f"}, {"x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_merge_from_a_scalar_or_null_is_invalid, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<<: x\n", errc::invalid_merge, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("x:\n  <<: 1\n", errc::invalid_merge, 5, 2, 3));
    BOOST_TEST(fails_at<Tree>("<<:\n", errc::invalid_merge, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("a: &n\n<<: *n\n", errc::invalid_merge, 6, 2, 1));
    BOOST_TEST(fails_at<Tree>("a: &s [1]\n<<: *s\n", errc::invalid_merge, 10, 2, 1));
    BOOST_TEST(fails_at<Tree>("<<: [{a: 1}, x]\n", errc::invalid_merge, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("<<: [[{a: 1}]]\n", errc::invalid_merge, 0, 1, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_merge_from_a_mapping_with_a_payload_is_invalid, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a: &a {$b64: aGk}\n<<: *a\n", errc::invalid_merge, 18, 2, 1));
    BOOST_TEST(fails_at<Tree>("x: {<<: {$: p, k: v}}", errc::invalid_merge, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>("x: {<<: [{$: p}]}", errc::invalid_merge, 4, 1, 5));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_marker_key_beside_a_merge_key_is_invalid, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("b: &b {a: 1}\nx: {<<: *b, $: p}\n", errc::invalid_merge, 17, 2, 5));
    BOOST_TEST(
        fails_at<Tree>("b: &b {a: 1}\nx: {$b64: aGk, <<: *b}\n", errc::invalid_merge, 28, 2, 16));
    BOOST_TEST(fails_at<Tree>("x: {<<: {a: 1}, $b64:aGk: v}", errc::invalid_merge, 4, 1, 5));
    for (auto const marker : {"$key: k", "$items: [a]", "$pairs: [{a: 1}]"}) {
        BOOST_TEST(fails_at<Tree>(std::string("x: {<<: {a: 1}, ") + marker + "}",
                                  errc::invalid_merge, 4, 1, 5));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merged_and_escaped_keys_are_plain_keys_beside_a_merge, Tree,
                              documents) {
    BOOST_TEST(
        reads_as("b: &b {a: 1}\nx: {<<: *b, $$: q}\n",
                 bq::make_tree<Tree>({{"b", {{"a", "1"}}}, {"x", {{"a", "1"}, {"$", "q"}}}})));
    BOOST_TEST(reads_as("b: &b {$$: q}\nx: {<<: *b}\n",
                        bq::make_tree<Tree>({{"b", {{"$", "q"}}}, {"x", {{"$", "q"}}}})));
    BOOST_TEST(reads_as("x: {<<: {$$b64: aGk}}", bq::make_tree<Tree>({{"x", {{"$b64", "aGk"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_bomb_is_stopped_by_the_entry_limit, Tree, documents) {
    std::string text = "a: &a [x, x, x, x, x, x, x, x, x, x]\n";
    for (auto const& [name, alias] : {std::pair{"b: &b", "*a"},
                                      {"c: &c", "*b"},
                                      {"d: &d", "*c"},
                                      {"e: &e", "*d"},
                                      {"f: &f", "*e"},
                                      {"g: &g", "*f"}}) {
        text += std::string(name) + " [";
        for (int i = 0; i < 10; ++i) {
            text += std::string(i == 0 ? "" : ", ") + alias;
        }
        text += "]\n";
    }
    auto const result = bq::yaml::read<Tree>(text, {.max_entries = 100000});
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc::entry_limit));
    BOOST_TEST(text.substr(result.error().offset, 3) == "*d,");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_depth_limit_checks_the_height_of_copies, Tree, documents) {
    auto const text = "a: &a [[x]]\nb: [*a]\n"sv;
    BOOST_TEST(fails_at<Tree>(text, errc::depth_limit, 16, 2, 5, {.max_depth = 3}));
    BOOST_TEST(bq::yaml::read<Tree>(text, {.max_depth = 4}).has_value());
}

BOOST_AUTO_TEST_CASE_TEMPLATE(copies_and_merged_entries_count_against_the_entry_limit, Tree,
                              documents) {
    auto const copied = "a: &a {k: 1, l: 2}\nb: *a\n"sv;
    BOOST_TEST(fails_at<Tree>(copied, errc::entry_limit, 22, 2, 4, {.max_entries = 6}));
    BOOST_TEST(bq::yaml::read<Tree>(copied, {.max_entries = 7}).has_value());
    auto const merged = "a: &a {k: 1, l: 2}\nb: {<<: *a}\n"sv;
    BOOST_TEST(fails_at<Tree>(merged, errc::entry_limit, 23, 2, 5, {.max_entries = 6}));
    BOOST_TEST(bq::yaml::read<Tree>(merged, {.max_entries = 7}).has_value());
    BOOST_TEST(
        fails_at<Tree>("b: {<<: {k: 1, l: 2}}", errc::entry_limit, 4, 1, 5, {.max_entries = 3}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_quoted_or_string_tagged_merge_key_is_a_plain_key, Tree, documents) {
    BOOST_TEST(reads_as("\"<<\": x\n", bq::make_tree<Tree>({{"<<", "x"}})));
    BOOST_TEST(reads_as("'<<': x\n", bq::make_tree<Tree>({{"<<", "x"}})));
    BOOST_TEST(reads_as("!!str <<: x\n", bq::make_tree<Tree>({{"<<", "x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(tags_are_dropped, Tree, documents) {
    BOOST_TEST(reads_as("!Ref x", bq::make_tree<Tree>({{bq::self, "x"}})));
    BOOST_TEST(reads_as("a: !!int 42\n!!str b: !custom c\n",
                        bq::make_tree<Tree>({{"a", "42"}, {"b", "c"}})));
    BOOST_TEST(
        reads_as("!!map {a: !!seq [b]}", bq::make_tree<Tree>({{"a", {{bq::append(""sv), "b"}}}})));
    BOOST_TEST(reads_as("!!pairs [{a: 1}, {a: 2}]", bq::make_tree<Tree>({
                                                        {bq::append(""sv), {{"a", "1"}}},
                                                        {bq::append(""sv), {{"a", "2"}}},
                                                    })));
    BOOST_TEST(reads_as("%TAG !e! tag:example.com,2000:\n---\n!e!thing x\n",
                        bq::make_tree<Tree>({{bq::self, "x"}})));
    BOOST_TEST(reads_as("!<tag:yaml.org,2002:str> x", bq::make_tree<Tree>({{bq::self, "x"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_value_is_its_decoded_bytes, Tree, documents) {
    BOOST_TEST(reads_as("!!binary aGk", bq::make_tree<Tree>({{bq::self, "hi"}})));
    BOOST_TEST(reads_as("a: !!binary AP8=\n", bq::make_tree<Tree>({{"a", "\x00\xFF"sv}})));
    BOOST_TEST(reads_as("a: !!binary |\n  AAEC\n  AwQF\n  Bg\n",
                        bq::make_tree<Tree>({{"a", "\x00\x01\x02\x03\x04\x05\x06"sv}})));
    BOOST_TEST(reads_as("[!!binary \"AA E\\tC\", !<tag:yaml.org,2002:binary> '/w']",
                        bq::make_tree<Tree>({
                            {bq::append(""sv), "\x00\x01\x02"sv},
                            {bq::append(""sv), "\xFF"},
                        })));
    BOOST_TEST(reads_as("a: !!binary\nb: !!binary ''\n", bq::make_tree<Tree>({{"a"}, {"b"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_binary_key_is_its_decoded_bytes, Tree, documents) {
    BOOST_TEST(reads_as("!!binary /w: v\n", bq::make_tree<Tree>({{"\xFF", "v"}})));
    BOOST_TEST(reads_as("? !!binary |\n  JGs=\n: v\n", bq::make_tree<Tree>({{"$k", "v"}})));
    BOOST_TEST(
        reads_as("[!!binary JA: v]", bq::make_tree<Tree>({{bq::append(""sv), {{"$", "v"}}}})));
    BOOST_TEST(reads_as("!!binary JA: p\nk: v\n", bq::make_tree<Tree>({{"$", "p"}, {"k", "v"}})));
    BOOST_TEST(reads_as("!!binary JCR4: w\n", bq::make_tree<Tree>({{"$$x", "w"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_that_is_not_base64_is_text_without_the_tag, Tree, documents) {
    BOOST_TEST(reads_as("a: !!binary '@@@'\n!!binary '@k': x\n",
                        bq::make_tree<Tree>({{"a", "@@@"}, {"@k", "x"}})));
    BOOST_TEST(reads_as("a: !!binary aGk==\nb: !!binary aGl\nc: !!binary a\n",
                        bq::make_tree<Tree>({{"a", "aGk=="}, {"b", "aGl"}, {"c", "a"}})));
    BOOST_TEST(reads_as("a: !!binary |\n  aGk\n  @\nb: !!binary |-\n    @x\n    y\n",
                        bq::make_tree<Tree>({{"a", "aGk\n@\n"}, {"b", "@x\ny"}})));
    BOOST_TEST(
        reads_as("- !!binary 'it''s'\n- !!binary\n  a b\n  @\n", bq::make_tree<Tree>({
                                                                     {bq::append(""sv), "it's"},
                                                                     {bq::append(""sv), "a b @"},
                                                                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_text_is_decoded_after_quoting_rules, Tree, documents) {
    BOOST_TEST(reads_as("a: !!binary \"\\x41A\"\nb: !!binary 'aG\n  k'\n",
                        bq::make_tree<Tree>({{"a", "\x00"sv}, {"b", "hi"}})));
    BOOST_TEST(
        reads_as("a: !!binary\n  \"\\x41\": v\n", bq::make_tree<Tree>({{"a", {{"A", "v"}}}})));
    BOOST_TEST(reads_as("a: !!binary >\n  aG\n  k\n", bq::make_tree<Tree>({{"a", "hi"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(yaml_1_1_directives_and_words_are_read_as_core_text, Tree,
                              documents) {
    BOOST_TEST(reads_as("%YAML 1.1\n---\nyes: no\non: off\n",
                        bq::make_tree<Tree>({{"yes", "no"}, {"on", "off"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(markers_are_fitted_as_in_json, Tree, documents) {
    BOOST_TEST(reads_as("$: p\nk: v\n", bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}})));
    BOOST_TEST(reads_as("a: {$b64: aGk}\n", bq::make_tree<Tree>({{"a", "hi"}})));
    BOOST_TEST(reads_as("$b64:aGk: v\n", bq::make_tree<Tree>({{"hi", "v"}})));
    BOOST_TEST(reads_as("$key: k\n$items: [a, b]\n", bq::make_tree<Tree>({
                                                         {bq::append("k"sv), "a"},
                                                         {bq::append("k"sv), "b"},
                                                     })));
    BOOST_TEST(reads_as("$pairs:\n  - a: 1\n  - b: 2\n  - a: 3\n", bq::make_tree<Tree>({
                                                                       {bq::append("a"sv), "1"},
                                                                       {bq::append("b"sv), "2"},
                                                                       {bq::append("a"sv), "3"},
                                                                   })));
    BOOST_TEST(reads_as("$$x: 1\n\"$$\": 2\n", bq::make_tree<Tree>({{"$x", "1"}, {"$", "2"}})));
    BOOST_TEST(reads_as("$: [a]\n", bq::make_tree<Tree>({{"$", {{bq::append(""sv), "a"}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merges_inside_marker_values_leave_the_markers_fitted, Tree,
                              documents) {
    BOOST_TEST(reads_as("$key: k\n$items: [{<<: {a: 1}, b: 2}, {c: 3, $: p}]\n$: q\n",
                        bq::make_tree<Tree>({
                            {bq::self, "q"},
                            {bq::append("k"sv), {{"a", "1"}, {"b", "2"}}},
                            {bq::append("k"sv), {{bq::self, "p"}, {"c", "3"}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_as_a_marker_value_is_fitted_like_its_written_node, Tree,
                              documents) {
    BOOST_TEST(reads_as(
        "l: &l p\nm: &m {k: v}\nx: {$: *l, a: *m, s: [*l]}\n",
        bq::make_tree<Tree>({
            {"l", "p"},
            {"m", {{"k", "v"}}},
            {"x", {{bq::self, "p"}, {"a", {{"k", "v"}}}, {"s", {{bq::append(""sv), "p"}}}}},
        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_utf8_byte_order_mark_is_skipped_and_counted_in_positions, Tree,
                              documents) {
    BOOST_TEST(reads_as("\xEF\xBB\xBF"
                        "a: b\n",
                        bq::make_tree<Tree>({{"a", "b"}})));
    BOOST_TEST(reads_as("\xEF\xBB\xBF", Tree()));
    BOOST_TEST(fails_at<Tree>("\xEF\xBB\xBF"
                              "a: *x\n",
                              errc::unknown_anchor, 6, 1, 7));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_utf16_or_utf32_byte_order_mark_is_an_unsupported_encoding, Tree,
                              documents) {
    for (auto const text : {"\xFE\xFF\0a"sv,
                            "\xFF\xFE"
                            "a\0"sv,
                            "\0\0\xFE\xFF\0\0\0a"sv,
                            "\xFF\xFE\0\0"
                            "a\0\0\0"sv}) {
        BOOST_TEST(fails_at<Tree>(text, errc::unsupported_encoding, 0, 1, 1));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(truncated_input_is_an_unexpected_end, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("[a, b", errc::unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("a: [b, {c: d", errc::unexpected_end, 12, 1, 13));
    BOOST_TEST(fails_at<Tree>("\"abc\n", errc::unexpected_end, 5, 2, 1));
    BOOST_TEST(fails_at<Tree>("a: 'x", errc::unexpected_end, 5, 1, 6));
    BOOST_TEST(fails_at<Tree>("[a,\n\n", errc::unexpected_end, 5, 3, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bad_syntax_is_a_syntax_error_with_its_position, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a: b: c\n", errc::syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("{a: [b}\n", errc::syntax, 6, 1, 7));
    BOOST_TEST(fails_at<Tree>("a:\n  - b\n c: d\n", errc::syntax, 9, 3, 1));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reaching_the_depth_limit_is_an_error, Tree, documents) {
    auto const nested = bq::make_tree<Tree>({{"a", {{"b", "c"}}}});
    BOOST_TEST(reads_as("a: {b: c}", nested, {.max_depth = 2}));
    BOOST_TEST(reads_as("a:\n  b: c\n", nested, {.max_depth = 2}));
    BOOST_TEST(fails_at<Tree>("a: {b: c}", errc::depth_limit, 3, 1, 4, {.max_depth = 1}));
    BOOST_TEST(fails_at<Tree>("[[[a]]]", errc::depth_limit, 2, 1, 3, {.max_depth = 2}));
    BOOST_TEST(fails_at<Tree>("- - a\n", errc::depth_limit, 2, 1, 3, {.max_depth = 1}));
    BOOST_TEST(fails_at<Tree>("[a: b]", errc::depth_limit, 1, 1, 2, {.max_depth = 1}));
    BOOST_TEST(reads_as("a", bq::make_tree<Tree>({{bq::self, "a"}}), {.max_depth = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_depth_limit_of_zero_means_no_limit, Tree, documents) {
    std::size_t const depth = 1000;
    auto const text = std::string(depth, '[') + "a" + std::string(depth, ']');
    auto const result = bq::yaml::read<Tree>(text);
    BOOST_TEST_REQUIRE(result.has_value());
    std::size_t levels = 0;
    for (auto const* entry = &*result; !entry->children().empty();
         entry = &entry->children().begin()->second) {
        ++levels;
    }
    BOOST_TEST(levels == depth);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reaching_the_entry_limit_is_an_error, Tree, documents) {
    auto const listed = bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}});
    BOOST_TEST(reads_as("[a, b]", listed, {.max_entries = 3}));
    BOOST_TEST(reads_as("[a, b]", listed, {.max_entries = 0}));
    BOOST_TEST(fails_at<Tree>("[a, b]", errc::entry_limit, 4, 1, 5, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>("- a\n- 'b'\n", errc::entry_limit, 7, 2, 4, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>("a: 1\nb: 2\n", errc::entry_limit, 5, 2, 1, {.max_entries = 2}));
    BOOST_TEST(fails_at<Tree>("[a: b]", errc::entry_limit, 1, 1, 2, {.max_entries = 2}));
    BOOST_TEST(
        fails_at<Tree>("[a, !!binary aGk]", errc::entry_limit, 13, 1, 14, {.max_entries = 2}));
    BOOST_TEST(
        fails_at<Tree>("{!!binary /w: v}", errc::entry_limit, 10, 1, 11, {.max_entries = 1}));
    BOOST_TEST(reads_as("a", bq::make_tree<Tree>({{bq::self, "a"}}), {.max_entries = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_documents_survive_a_round_trip_through_the_writer, Tree,
                              documents) {
    auto const original = text_document<Tree>();
    BOOST_TEST(reads_as(yaml_text(original), original));
    BOOST_TEST(reads_as(yaml_text(Tree()), Tree()));
    auto const leaf = bq::make_tree<Tree>({{bq::self, "one\ntwo"}});
    BOOST_TEST(reads_as(yaml_text(leaf), leaf));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_payloads_and_keys_survive_a_round_trip_through_the_writer,
                              Tree, documents) {
    auto const plain_limit = std::string(128, 'p');
    auto const over_plain_limit = std::string(129, 'p');
    auto const text_limit = std::string(16384, 't');
    auto const over_text_limit = std::string(16385, 't');
    auto const long_key = std::string(1100, 'k');
    auto const original = bq::make_tree<Tree>({
        {"leaf", "\x00\x01\xFF"sv},
        {"controls", "a\x01\x7F"},
        {"c1", "a\xC2\x85"},
        {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
        {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
        {bq::append("\x01"sv)},
        {bq::append("\x01"sv), {{bq::self, "p"}, {"$env", "e"}}},
        {"$env", {{"$key", "k"}, {"$tree", "t"}}},
        {"$b64:AQ", "named like a binary key"},
        {"$", "dollar key"},
        {"same", {{bq::append("\xFE"sv), "1"}, {bq::append("\xFE"sv), {{bq::self, "\xFF"}}}}},
        {"$b64", "/w"},
        {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
        {"", "empty key"},
        {"empty"},
        {"plain", std::string_view(plain_limit)},
        {"quoted", std::string_view(over_plain_limit)},
        {std::string_view(plain_limit), "1"},
        {std::string_view(over_plain_limit), "2"},
        {"text", std::string_view(text_limit)},
        {"binary", std::string_view(over_text_limit)},
        {std::string_view(text_limit), "3"},
        {std::string_view(over_text_limit), "4"},
        {std::string_view(long_key), "5"},
        {"\xFF" + long_key, "6"},
        {"block", std::string(1000, '\x00')},
    });
    BOOST_TEST(reads_as(yaml_text(original), original));
    for (auto const& leaf : {bq::make_tree<Tree>({{bq::self, "\x00"sv}}),
                             bq::make_tree<Tree>({{bq::self, std::string(100, '\x00')}})}) {
        BOOST_TEST(reads_as(yaml_text(leaf), leaf));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(float_arrays_and_matrices_survive_a_round_trip_as_binary, Tree,
                              documents) {
    std::vector<float> const array{1.0f, -0.5f, 3.25f, 1e-30f, 0.0f};
    std::vector<double> matrix(64 * 64);
    for (std::size_t i = 0; i < matrix.size(); ++i) {
        matrix[i] = static_cast<double>(i) / 7.0;
    }
    std::vector<float> const no_zero_bytes{1.1f, 2.2f};
    Tree original;
    original.children().emplace_back("array").second.payload().assign_range(
        std::as_bytes(std::span(array)));
    original.children().emplace_back("matrix").second.payload().assign_range(
        std::as_bytes(std::span(matrix)));
    original.children()
        .emplace_back("no zero bytes")
        .second.payload()
        .assign_range(std::as_bytes(std::span(no_zero_bytes)));
    auto const text = yaml_text(original);
    BOOST_TEST(text.starts_with("array: !!binary "));
    BOOST_TEST(text.find("matrix: !!binary |\n") != std::string::npos);
    BOOST_TEST(text.find("no zero bytes: !!binary ") != std::string::npos);
    BOOST_TEST(reads_as(text, original));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(native_json_output_reads_as_the_same_document, Tree, documents) {
    auto const original = text_document<Tree>();
    BOOST_TEST(reads_as(json_text(original), original));
    BOOST_TEST(reads_as(json_text(original, 2), original));
    auto const binary = bq::make_tree<Tree>({
        {"leaf", "\x00\x01\xFF"sv},
        {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
        {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
        {"$b64:AQ", "named like a binary key"},
        {"$b64", "/w"},
        {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
    });
    BOOST_TEST(reads_as(json_text(binary), binary));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text = "a key too long for the small string buffer:\n"
                      "  - a payload too long for the inline buffer\n"
                      "  - {$b64: AAECAwQFBgcICQoLDA0ODxAR}\n"
                      "$b64:/w: {$: beside, k: v}\n"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    bq::test::switchable_resource failing(true);
    std::optional<bq::test::pmr_doc> result;
    {
        bq::test::default_resource_scope scope(&failing);
        std::pmr::polymorphic_allocator<> const allocator(&arena);
        result = bq::yaml::read<bq::test::pmr_doc>(text, {}, allocator).value();
        BOOST_TEST((bq::yaml::read<bq::test::pmr_doc>(text, allocator).value() == *result));
        BOOST_TEST(
            (bq::yaml::read<bq::test::pmr_doc>(text, bq::format::native, allocator).value() ==
             *result));
        BOOST_TEST(
            (bq::yaml::read<bq::test::pmr_doc>(text, bq::format::native, {}, allocator).value() ==
             *result));
    }
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [key, list] = *result->children().begin();
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(list.get_allocator().resource() == &arena);
    BOOST_TEST((*result == bq::make_tree<bq::test::pmr_doc>({
                               {"a key too long for the small string buffer",
                                {{bq::append(""sv), "a payload too long for the inline buffer"},
                                 {bq::append(""sv), "\x00\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A"
                                                    "\x0B\x0C\x0D\x0E\x0F\x10\x11"sv}}},
                               {"\xFF", {{bq::self, "beside"}, {"k", "v"}}},
                           })));
}

BOOST_AUTO_TEST_CASE(allocator_exceptions_pass_through) {
    auto const text = "a key too long for the small string buffer: v\n"sv;
    bq::test::switchable_resource failing(true);
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::yaml::read<bq::test::pmr_doc>(text, {}, allocator), std::bad_alloc);
}

BOOST_AUTO_TEST_CASE(any_tree_with_string_keys_and_byte_payloads_can_be_read) {
    using tree = bq::assoc_tree<
        std::string,
        bq::flexarray<std::byte, bq::test::sensor_blob, bq::test::misaligned_allocator<std::byte>>,
        std::hash<std::string>, std::equal_to<std::string>, std::allocator<void>, std::vector>;
    auto const text = "$: p\na: [1, {$b64: /w}]\n$$b: ''\n$b64:AQ: x\n"sv;
    auto const result = bq::yaml::read<tree>(text);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 3u);
    BOOST_TEST(json_text(*result) == R"({"$":"p","a":["1",{"$b64":"/w"}],"$$b":"","$b64:AQ":"x"})");
}

BOOST_AUTO_TEST_CASE(input_can_be_a_string_a_character_array_or_a_byte_vector) {
    auto const expected = bq::make_doc({{"a", "b"}});
    std::string const text = "a: b";
    BOOST_TEST((bq::yaml::read(text) == expected));
    BOOST_TEST((bq::yaml::read(std::string(text)) == expected));
    BOOST_TEST((bq::yaml::read(std::string_view(text)) == expected));
    BOOST_TEST((bq::yaml::read("a: b") == expected));
    BOOST_TEST((bq::yaml::read(std::vector<char>(text.begin(), text.end())) == expected));
    BOOST_TEST((bq::yaml::read(text, bq::format::native) == expected));
}

BOOST_AUTO_TEST_CASE(a_character_array_loses_only_a_trailing_nul) {
    BOOST_TEST((bq::yaml::read("a: b") == bq::make_doc({{"a", "b"}})));

    char const unterminated[] = {'a', ':', ' ', 'b'};
    BOOST_TEST((bq::yaml::read(unterminated) == bq::make_doc({{"a", "b"}})));

    char const padded[16] = "a: b\0 x: [";
    BOOST_TEST(!bq::yaml::read(padded).has_value());
}

BOOST_AUTO_TEST_CASE(the_input_is_left_unchanged) {
    std::string const original = "a: \"x\\ty\"\nb: 'it''s'\nc: |\n  l\n";
    std::string text = original;
    BOOST_TEST_REQUIRE(bq::yaml::read(text).has_value());
    BOOST_TEST(text == original);
}

BOOST_AUTO_TEST_SUITE_END()
