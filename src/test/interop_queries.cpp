#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/json.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>
#include <bq/path.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <iterator>
#include <ranges>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::annotation::node_kind;
using bq::test::documents;

template <class Tree>
Tree interop_read(std::string_view text) {
    auto result = bq::json.read<Tree>(text, bq::profile::interop);
    BOOST_REQUIRE(result.has_value());
    return *std::move(result);
}

template <class Tree>
Tree const& member(Tree const& tree, std::string_view key) {
    return tree.children().find(key)->second;
}

template <class Tree>
std::string json_write(Tree const& tree) {
    std::string text;
    auto const result = bq::json.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel),
        bq::profile::interop);
    BOOST_REQUIRE(result.has_value());
    return text;
}

} // namespace

BOOST_AUTO_TEST_SUITE(interop_queries)

BOOST_AUTO_TEST_CASE_TEMPLATE(kind_follows_the_classification, Tree, documents) {
    auto const tree = interop_read<Tree>(
        R"({"s": "text", "n": null, "i": 1, "a": [1, 2], "e": [], "m": {"k": "v"}, "o": {}})");
    BOOST_TEST((bq::annotation::kind(tree) == node_kind::mapping));
    BOOST_TEST((bq::annotation::kind(member(tree, "s")) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(member(tree, "n")) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(member(tree, "i")) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(member(tree, "a")) == node_kind::sequence));
    BOOST_TEST((bq::annotation::kind(member(tree, "e")) == node_kind::sequence));
    BOOST_TEST((bq::annotation::kind(member(tree, "m")) == node_kind::mapping));
    BOOST_TEST((bq::annotation::kind(member(tree, "o")) == node_kind::mapping));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(kind_of_a_scalar_with_attributes_ignores_its_payload, Tree,
                              documents) {
    auto const empty_null = bq::make_tree<Tree>({{"$bq:t", "null"}});
    auto const anchored_descriptor =
        bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"$bq:t", "!Ref"}, {"$bq:a", "x"}});
    auto const escaped_key = bq::make_tree<Tree>({{"$$bq:t", "null"}});
    auto const sequence_descriptor = bq::make_tree<Tree>({{bq::self, "$bq:[!t]&s"}, {"", "x"}});
    BOOST_TEST((bq::annotation::kind(empty_null) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(anchored_descriptor) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(escaped_key) == node_kind::mapping));
    BOOST_TEST((bq::annotation::kind(sequence_descriptor) == node_kind::sequence));
    BOOST_TEST((bq::annotation::kind(bq::make_tree<Tree>({{bq::self, "$bq:{}&m"}})) ==
                node_kind::mapping));
    BOOST_TEST(
        (bq::annotation::kind(bq::make_tree<Tree>({{bq::self, "$bq:x"}})) == node_kind::scalar));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(every_registered_attribute_counts_toward_a_scalar, Tree, documents) {
    auto const tagged = bq::make_tree<Tree>({{bq::self, "0"}, {"$bq:x", "0"}});
    auto const nested = bq::make_tree<Tree>(
        {{bq::self, "1"}, {"$bq:t", "int"}, {"$bq:x", "55799"}, {"$bq:x", "1"}});
    auto const unregistered = bq::make_tree<Tree>({{"$bq:y", "1"}});
    BOOST_TEST((bq::annotation::kind(tagged) == node_kind::scalar));
    BOOST_TEST((bq::annotation::kind(nested) == node_kind::scalar));
    BOOST_TEST(bq::annotation::qualifier(nested) == "int"sv);
    BOOST_TEST((bq::annotation::kind(unregistered) == node_kind::mapping));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(qualifier_comes_from_the_type_attribute_or_the_descriptor, Tree,
                              documents) {
    auto const tree = interop_read<Tree>(
        R"({"s": "text", "n": null, "i": 1, "b": true, "a": [1], "m": {"k": "v"}, "o": {}})");
    BOOST_TEST(bq::annotation::qualifier(member(tree, "s")) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "n")) == "null"sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "i")) == "num"sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "b")) == "bool"sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "a")) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "m")) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(member(tree, "o")) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(tree) == ""sv);

    auto const scalar = bq::make_tree<Tree>({{bq::self, "x"}, {"$bq:a", "s"}, {"$bq:t", "!Ref"}});
    BOOST_TEST(bq::annotation::qualifier(scalar) == "!Ref"sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:[!GetAtt]"}})) ==
               "!GetAtt"sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:[omap]&s"}})) ==
               "omap"sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:{}&base"}})) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:[!<a]b&c>]&s"}})) ==
               "!<a]b&c>"sv);
    BOOST_TEST(bq::annotation::qualifier(
                   bq::make_tree<Tree>({{bq::self, "$bq:{set}"}, {"k", "v"}})) == "set"sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:[x"}})) == ""sv);
    BOOST_TEST(bq::annotation::qualifier(bq::make_tree<Tree>({{bq::self, "$bq:t"}})) == ""sv);
}

BOOST_AUTO_TEST_CASE(escaped_adds_one_dollar_to_reserved_spellings_only) {
    BOOST_TEST(bq::annotation::escaped("$bq:[]") == "$$bq:[]"sv);
    BOOST_TEST(bq::annotation::escaped("$bq:*db_password") == "$$bq:*db_password"sv);
    BOOST_TEST(bq::annotation::escaped("$$bq:t") == "$$$bq:t"sv);
    BOOST_TEST(bq::annotation::escaped("$bq:") == "$$bq:"sv);
    BOOST_TEST(bq::annotation::escaped("plain") == "plain"sv);
    BOOST_TEST(bq::annotation::escaped("") == ""sv);
    BOOST_TEST(bq::annotation::escaped("$") == "$"sv);
    BOOST_TEST(bq::annotation::escaped("$bq") == "$bq"sv);
    BOOST_TEST(bq::annotation::escaped("x$bq:t") == "x$bq:t"sv);
    BOOST_TEST(bq::annotation::escaped("$t:num") == "$t:num"sv);
}

BOOST_AUTO_TEST_CASE(unescaped_removes_the_escape) {
    BOOST_TEST(bq::annotation::unescaped("$$bq:[]") == "$bq:[]"sv);
    BOOST_TEST(bq::annotation::unescaped("$$$bq:t") == "$$bq:t"sv);
    BOOST_TEST(bq::annotation::unescaped("plain") == "plain"sv);
    BOOST_TEST(bq::annotation::unescaped("$$") == "$$"sv);
    BOOST_TEST(bq::annotation::unescaped("$bq:[]") == "$bq:[]"sv);
}

BOOST_AUTO_TEST_CASE(unescaped_reverses_escaped) {
    for (auto const text : {""sv, "plain"sv, "$"sv, "$$"sv, "$bq"sv, "$bq:"sv, "$bq:t"sv,
                            "$$bq:t"sv, "$$$bq:*x"sv, "$b64:"sv, "bq:x"sv, "$ bq:x"sv}) {
        BOOST_TEST(bq::annotation::unescaped(bq::annotation::escaped(text)) == text, text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(escaped_text_is_what_the_reader_stores, Tree, documents) {
    auto const tree = interop_read<Tree>(R"({"$bq:[]": "$bq:*db_password", "$$bq:t": "x"})");
    auto const expected = bq::make_tree<Tree>({
        {bq::annotation::escaped("$bq:[]"), bq::annotation::escaped("$bq:*db_password")},
        {bq::annotation::escaped("$$bq:t"), "x"},
    });
    BOOST_TEST((tree == expected));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(untrusted_text_must_be_escaped_before_a_raw_put, Tree, documents) {
    Tree raw;
    raw.put(bq::single("value"sv), "$bq:[]");
    raw.put(bq::single("secret"sv), "$bq:*db_password");
    BOOST_TEST((bq::annotation::kind(member(raw, "value")) == node_kind::sequence));

    Tree escaped;
    escaped.put(bq::single("value"sv), bq::annotation::escaped("$bq:[]"));
    escaped.put(bq::single("secret"sv), bq::annotation::escaped("$bq:*db_password"));
    escaped.put(bq::single(bq::annotation::escaped("$bq:<<")), "key");
    BOOST_TEST((bq::annotation::kind(member(escaped, "value")) == node_kind::scalar));
    BOOST_TEST(json_write(escaped) ==
               R"({"value":"$bq:[]","secret":"$bq:*db_password","$bq:<<":"key"})"sv);
}

BOOST_AUTO_TEST_SUITE_END()
