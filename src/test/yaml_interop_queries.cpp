#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/interop.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <iterator>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::annotation::node_kind;
using bq::test::documents;

template <class Tree>
Tree interop_read(std::string_view text) {
    auto result = bq::yaml.read<Tree>(text, bq::profile::interop);
    BOOST_REQUIRE(result.has_value());
    return *std::move(result);
}

template <class Tree>
Tree const& member(Tree const& tree, std::string_view key) {
    auto const found = tree.children().find(key);
    BOOST_REQUIRE(found != tree.children().end());
    return found->second;
}

template <class Tree>
Tree const& element(Tree const& tree, std::size_t index) {
    return std::next(tree.children().begin(), static_cast<std::ptrdiff_t>(index))->second;
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_interop_queries)

BOOST_AUTO_TEST_CASE_TEMPLATE(anchor_comes_from_the_anchor_attribute_or_the_descriptor, Tree,
                              documents) {
    auto const tree = interop_read<Tree>("s: &s x\n"
                                         "t: &t !Ref y\n"
                                         "n: &n\n"
                                         "l: &l [1]\n"
                                         "m: &m {a: 1}\n"
                                         "e: !include &e {}\n"
                                         "v: !<a]b&c> &v [2]\n"
                                         "p: plain\n"
                                         "q: [3]\n"
                                         "r: {b: 2}\n"
                                         "u: *s\n");
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "s")) == "s"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "t")) == "t"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "n")) == "n"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "l")) == "l"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "m")) == "m"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "e")) == "e"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "v")) == "v"sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "p")) == ""sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "q")) == ""sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "r")) == ""sv);
    BOOST_TEST(bq::format::yaml::anchor(member(tree, "u")) == ""sv);
    BOOST_TEST(bq::format::yaml::anchor(tree) == ""sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(queries_on_tagged_and_anchored_nodes, Tree, documents) {
    auto const tree = interop_read<Tree>("- &a !Ref x\n"
                                         "- !!null\n"
                                         "- &b !!set {k: null}\n"
                                         "- !GetAtt [a, b]\n"
                                         "- &c\n"
                                         "- *a\n");
    BOOST_TEST((bq::annotation::kind(tree) == node_kind::sequence));
    BOOST_TEST((bq::annotation::kind(element(tree, 0)) == node_kind::scalar));
    BOOST_TEST(bq::annotation::qualifier(element(tree, 0)) == "!Ref"sv);
    BOOST_TEST(bq::format::yaml::anchor(element(tree, 0)) == "a"sv);
    BOOST_TEST(bq::annotation::qualifier(element(tree, 1)) == "null"sv);
    BOOST_TEST((bq::annotation::kind(element(tree, 2)) == node_kind::mapping));
    BOOST_TEST(bq::annotation::qualifier(element(tree, 2)) == "set"sv);
    BOOST_TEST(bq::format::yaml::anchor(element(tree, 2)) == "b"sv);
    BOOST_TEST((bq::annotation::kind(element(tree, 3)) == node_kind::sequence));
    BOOST_TEST(bq::annotation::qualifier(element(tree, 3)) == "!GetAtt"sv);
    BOOST_TEST(bq::annotation::qualifier(element(tree, 4)) == "null"sv);
    BOOST_TEST(bq::format::yaml::anchor(element(tree, 4)) == "c"sv);
    BOOST_TEST((bq::annotation::kind(element(tree, 5)) == node_kind::scalar));
    BOOST_TEST(bq::annotation::qualifier(element(tree, 5)) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(element(tree, 5)) == "a"sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(alias_names_the_anchor_of_an_alias_leaf, Tree, documents) {
    auto const tree = interop_read<Tree>("a: &x 1\n"
                                         "b: *x\n"
                                         "c: '$bq:*x'\n"
                                         "d: x\n"
                                         "e: [1]\n"
                                         "f: {k: v}\n");
    BOOST_TEST(bq::format::yaml::alias(member(tree, "b")) == "x"sv);
    BOOST_TEST(bq::format::yaml::alias(member(tree, "a")) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(member(tree, "c")) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(member(tree, "d")) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(member(tree, "e")) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(member(tree, "f")) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(tree) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(
                   bq::make_tree<Tree>({{bq::self, "$bq:*x"}, {"$bq:t", "str"}})) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(bq::make_tree<Tree>({{bq::self, "$bq:*"}})) == ""sv);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(alias_of_a_key_names_the_anchor_of_a_key_alias, Tree, documents) {
    auto const tree = interop_read<Tree>("- &k name\n"
                                         "- {*k : w, '$bq:*k': x, plain: y, <<: {z: 1}}\n");
    auto const& keys = element(tree, 1).children();
    BOOST_REQUIRE(keys.size() == 4u);
    BOOST_TEST(bq::format::yaml::alias(keys.begin()->first) == "k"sv);
    BOOST_TEST(bq::format::yaml::alias(std::next(keys.begin(), 1)->first) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(std::next(keys.begin(), 2)->first) == ""sv);
    BOOST_TEST(bq::format::yaml::alias(std::next(keys.begin(), 3)->first) == ""sv);
    BOOST_TEST(bq::format::yaml::alias("$bq:*"sv) == ""sv);
    BOOST_TEST(bq::format::yaml::alias("$bq:*k"sv) == "k"sv);
}

BOOST_AUTO_TEST_SUITE_END()
