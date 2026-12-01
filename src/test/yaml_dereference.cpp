#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/dereference.hpp>
#include <bq/format/yaml/error.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <expected>
#include <initializer_list>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

using bq::format::yaml::dereference_errc;
using bq::test::documents;

template <class Tree>
Tree interop_read(std::string_view text) {
    auto result = bq::yaml.read<Tree>(text, bq::profile::interop);
    BOOST_TEST_REQUIRE(result.has_value(), "cannot read " << text);
    return *std::move(result);
}

template <class Tree>
std::expected<Tree, bq::format::yaml::dereference_error<Tree>>
dereferenced(std::string_view text, bq::format::yaml::dereference_options options = {}) {
    return bq::format::yaml::dereference(interop_read<Tree>(text), options);
}

template <class Tree>
bool dereferences_to(std::string_view text, Tree const& expected,
                     bq::format::yaml::dereference_options options = {}) {
    auto const result = dereferenced<Tree>(text, options);
    BOOST_TEST_REQUIRE(result.has_value(), "cannot dereference " << text);
    return *result == expected;
}

template <class Tree>
Tree entry(std::string_view key, Tree const& value) {
    Tree tree;
    tree.children().emplace_back(key).second = value;
    return tree;
}

template <class Tree>
bool fails_with(Tree const& document, dereference_errc errc, Tree const& failing_entry,
                bq::format::yaml::dereference_options options = {}) {
    auto const result = bq::format::yaml::dereference(document, options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc));
    BOOST_TEST((result.error().tree == failing_entry));
    return result.error().code == errc && result.error().tree == failing_entry;
}

template <class Tree>
Tree typed(std::string_view token, std::string_view type) {
    return bq::make_tree<Tree>({{bq::self, std::string(token)}, {"$bq:t", std::string(type)}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_dereference)

BOOST_AUTO_TEST_CASE(dereference_codes_have_their_category_messages_and_conditions) {
    using bq::format::errc;
    BOOST_TEST(std::string_view(bq::format::category<dereference_errc>().name()) ==
               "bq.yaml.dereference");
    struct row {
        dereference_errc code;
        std::string_view message;
        errc condition;
    };
    for (auto const& [code, message, condition] : {
             row{dereference_errc::unknown_anchor, "alias to an unknown anchor",
                 errc::invalid_value},
             row{dereference_errc::recursive_alias, "alias inside its own anchor",
                 errc::invalid_value},
             row{dereference_errc::unsupported_key, "merged key is not a scalar",
                 errc::unsupported},
             row{dereference_errc::invalid_merge, "invalid merge value", errc::invalid_value},
             row{dereference_errc::depth_limit, "max_depth exceeded", errc::depth_limit},
             row{dereference_errc::entry_limit, "max_entries exceeded", errc::entry_limit},
         }) {
        std::error_code const error = code;
        BOOST_TEST(error.message() == message);
        BOOST_TEST((error == condition));
        BOOST_TEST(bq::test::matches_only(error, condition));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_alias_becomes_a_copy_and_anchors_are_removed, Tree,
                              documents) {
    BOOST_TEST(
        dereferences_to("a: &x 1\nb: *x\nc: &m {d: e}\nf: *m\n", bq::make_tree<Tree>({
                                                                     {"a", typed<Tree>("1", "int")},
                                                                     {"b", typed<Tree>("1", "int")},
                                                                     {"c", {{"d", "e"}}},
                                                                     {"f", {{"d", "e"}}},
                                                                 })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(reference_errors_give_the_failing_entry, Tree, documents) {
    auto const leaf = [](std::string_view text) {
        return bq::make_tree<Tree>({{bq::self, std::string(text)}});
    };
    BOOST_TEST(fails_with(bq::make_tree<Tree>({{"a", "$bq:*x"}}), dereference_errc::unknown_anchor,
                          entry("a", leaf("$bq:*x"))));
    BOOST_TEST(
        fails_with(bq::make_tree<Tree>({{"a", "$bq:*x"}, {"b", {{"c", "$bq:*x"}, {"$bq:a", "x"}}}}),
                   dereference_errc::unknown_anchor, entry("a", leaf("$bq:*x"))));
    BOOST_TEST(fails_with(bq::make_tree<Tree>({{bq::self, "$bq:*x"}}),
                          dereference_errc::unknown_anchor, entry("", leaf("$bq:*x"))));
    BOOST_TEST(fails_with(bq::make_tree<Tree>({{"a", "$bq:*"}}), dereference_errc::unknown_anchor,
                          entry("a", leaf("$bq:*"))));
    BOOST_TEST(fails_with(bq::make_tree<Tree>({{"$bq:*", "v"}}), dereference_errc::unknown_anchor,
                          entry("$bq:*", leaf("v"))));
    BOOST_TEST(fails_with(bq::make_tree<Tree>({{"$bq:<<", "$bq:*"}}),
                          dereference_errc::unknown_anchor, entry("$bq:<<", leaf("$bq:*"))));
    auto const recursive = bq::make_tree<Tree>(
        {{"a", "$bq:{}&x"}, {"a", {{bq::self, "$bq:{}&x"}, {"b", {{"c", "$bq:*x"}}}}}});
    BOOST_TEST(
        fails_with(recursive, dereference_errc::recursive_alias, entry("c", leaf("$bq:*x"))));
    auto const recursive_key = bq::make_tree<Tree>({{bq::self, "$bq:{}&x"}, {"$bq:*x", "v"}});
    BOOST_TEST(
        fails_with(recursive_key, dereference_errc::recursive_alias, entry("$bq:*x", leaf("v"))));
    auto const container_key = bq::make_tree<Tree>({{"a", "$bq:{}&x"}, {"$bq:*x", "v"}});
    BOOST_TEST(
        fails_with(container_key, dereference_errc::unsupported_key, entry("$bq:*x", leaf("v"))));
    auto const scalar_merge = bq::make_tree<Tree>(
        {{"a", {{bq::self, "1"}, {"$bq:a", "s"}}}, {"m", {{"$bq:<<", "$bq:*s"}}}});
    BOOST_TEST(
        fails_with(scalar_merge, dereference_errc::invalid_merge, entry("$bq:<<", leaf("$bq:*s"))));
    auto const inline_scalar_merge =
        bq::make_tree<Tree>({{"m", {{"$bq:<<", {{bq::self, "1"}, {"$bq:t", "int"}}}}}});
    BOOST_TEST(fails_with(inline_scalar_merge, dereference_errc::invalid_merge,
                          entry("$bq:<<", typed<Tree>("1", "int"))));
    auto const mixed_sequence_merge = bq::make_tree<Tree>(
        {{"m", {{"$bq:<<", {{bq::self, "$bq:[]"}, {"", {{"a", "b"}}}, {"", "c"}}}}}});
    BOOST_TEST(fails_with(
        mixed_sequence_merge, dereference_errc::invalid_merge,
        entry("$bq:<<",
              bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {"", {{"a", "b"}}}, {"", "c"}}))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_alias_becomes_the_text_of_its_scalar_target, Tree, documents) {
    BOOST_TEST(
        dereferences_to("a: &k 200\n*k : v\nb: {*k : w}\n", bq::make_tree<Tree>({
                                                                {"a", typed<Tree>("200", "int")},
                                                                {"200", "v"},
                                                                {"b", {{"200", "w"}}},
                                                            })));
    BOOST_TEST(dereferences_to("a: &k '$bq:x'\n*k : v\n",
                               bq::make_tree<Tree>({{"a", "$$bq:x"}, {"$$bq:x", "v"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_copied_input_is_unchanged_after_an_error, Tree, documents) {
    auto const document = interop_read<Tree>("a: &x {b: 1}\nc: *x\nd: {<<: *x, e: f}\ng: *x\n");
    auto broken = document;
    broken.children().emplace_back("h").second = bq::make_tree<Tree>({{bq::self, "$bq:*y"}});
    auto const before = broken;
    BOOST_TEST(!bq::format::yaml::dereference(broken).has_value());
    BOOST_TEST((broken == before));
    BOOST_TEST(!bq::format::yaml::dereference(broken, {.max_entries = 3}).has_value());
    BOOST_TEST((broken == before));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_alias_refers_to_the_closest_preceding_anchor, Tree, documents) {
    BOOST_TEST(dereferences_to("- &a x\n- *a\n- &a [y, &a z, *a]\n- *a\n",
                               bq::make_tree<Tree>({
                                   {bq::self, "$bq:[]"},
                                   {"", "x"},
                                   {"", "x"},
                                   {"", {{bq::self, "$bq:[]"}, {"", "y"}, {"", "z"}, {"", "z"}}},
                                   {"", {{bq::self, "$bq:[]"}, {"", "y"}, {"", "z"}, {"", "z"}}},
                               })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(tags_and_types_stay_and_descriptors_lose_their_anchors, Tree,
                              documents) {
    BOOST_TEST(dereferences_to(
        "a: &s !!omap [&p !Ref x]\nb: &i !include {c: d}\ne: *s\nf: *i\ng: &n\nh: *n\n"
        "i: &e []\nj: !!binary &b aGk=\nk: *b\n",
        bq::make_tree<Tree>({
            {"a", {{bq::self, "$bq:[omap]"}, {"", typed<Tree>("x", "!Ref")}}},
            {"b", {{bq::self, "$bq:{!include}"}, {"c", "d"}}},
            {"e", {{bq::self, "$bq:[omap]"}, {"", typed<Tree>("x", "!Ref")}}},
            {"f", {{bq::self, "$bq:{!include}"}, {"c", "d"}}},
            {"g", typed<Tree>("", "null")},
            {"h", typed<Tree>("", "null")},
            {"i", "$bq:[]"},
            {"j", typed<Tree>("hi", "bin")},
            {"k", typed<Tree>("hi", "bin")},
        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_mappings_keep_a_descriptor_after_anchors_and_merges, Tree,
                              documents) {
    BOOST_TEST(
        dereferences_to("a: &base {}\nb: !include &t {}\nc: {<<: *base}\nd: !x {<<: *base}\ne: *t\n"
                        "f: &f {g: h}\ni: {<<: []}\n",
                        bq::make_tree<Tree>({
                            {"a", "$bq:{}"},
                            {"b", "$bq:{!include}"},
                            {"c", "$bq:{}"},
                            {"d", "$bq:{!x}"},
                            {"e", "$bq:{!include}"},
                            {"f", {{"g", "h"}}},
                            {"i", "$bq:{}"},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merge_keys_add_entries_at_their_position, Tree, documents) {
    auto const base = "b: &b {x: 1, y: 2}\nc: &c {y: 3, z: 4}\ns: &s [*b, *c]\n";
    auto const expected = [](std::initializer_list<std::pair<char const*, char const*>> entries) {
        Tree m;
        for (auto const& [key, value] : entries) {
            m.children().emplace_back(std::string_view(key)).second =
                std::string_view(value).empty()
                    ? Tree()
                    : bq::make_tree<Tree>({{bq::self, std::string(value)}, {"$bq:t", "int"}});
        }
        return m;
    };
    auto const merged = [&](std::string_view mapping) {
        auto result = dereferenced<Tree>(std::string(base) + "m: " + std::string(mapping) + "\n");
        BOOST_TEST_REQUIRE(result.has_value(), mapping);
        return result->children().find("m")->second;
    };
    BOOST_TEST((merged("{<<: *b}") == expected({{"x", "1"}, {"y", "2"}})));
    BOOST_TEST((merged("{a: 0, <<: *b, z: 9}") ==
                expected({{"a", "0"}, {"x", "1"}, {"y", "2"}, {"z", "9"}})));
    BOOST_TEST((merged("{x: 0, <<: *b}") == expected({{"x", "0"}, {"y", "2"}})));
    BOOST_TEST((merged("{<<: *b, x: 0}") == expected({{"y", "2"}, {"x", "0"}})));
    BOOST_TEST((merged("{<<: {x: 5}}") == expected({{"x", "5"}})));
    BOOST_TEST((merged("{<<: [*b, *c]}") == expected({{"x", "1"}, {"y", "2"}, {"z", "4"}})));
    BOOST_TEST((merged("{<<: *s}") == expected({{"x", "1"}, {"y", "2"}, {"z", "4"}})));
    BOOST_TEST((merged("{<<: *c, a: 0, <<: *b}") ==
                expected({{"y", "3"}, {"z", "4"}, {"a", "0"}, {"x", "1"}})));
    BOOST_TEST(
        (merged("{!!merge <<: *b, '<<': 0}") == expected({{"x", "1"}, {"y", "2"}, {"<<", "0"}})));
    BOOST_TEST((merged("{<<: {x: 5, x: 6}}") == expected({{"x", "5"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nested_merge_values_give_the_keys_of_the_native_reader, Tree,
                              documents) {
    auto const integer = [](std::string_view token) { return typed<Tree>(token, "int"); };
    auto const flat = bq::make_tree<Tree>(
        {{"x", {{"a", integer("1")}, {"b", integer("2")}, {"c", integer("3")}}}});
    BOOST_TEST(dereferences_to("x: {<<: {<<: {a: 1}, b: 2}, c: 3}", flat));
    BOOST_TEST(dereferences_to("x: {<<: [{<<: {a: 1}, b: 2}, {c: 3}]}", flat));
    BOOST_TEST(
        dereferences_to("x: {<<: {<<: {a: 1}, a: 2}, b: 3}",
                        bq::make_tree<Tree>({{"x", {{"a", integer("2")}, {"b", integer("3")}}}})));
    BOOST_TEST(dereferences_to(
        "p: &p {a: 1}\nx: {<<: {<<: *p, b: 2}, c: 3}\n",
        bq::make_tree<Tree>(
            {{"p", {{"a", integer("1")}}},
             {"x", {{"a", integer("1")}, {"b", integer("2")}, {"c", integer("3")}}}})));
    BOOST_TEST(dereferences_to("x: {<<: {<<: {a: 1}, b: 2}, c: 3, <<: {<<: {d: 4, a: 9}, e: 5}}",
                               bq::make_tree<Tree>({{"x",
                                                     {{"a", integer("1")},
                                                      {"b", integer("2")},
                                                      {"c", integer("3")},
                                                      {"d", integer("4")},
                                                      {"e", integer("5")}}}})));
    BOOST_TEST(fails_with(interop_read<Tree>("{<<: {<<: 1}}"), dereference_errc::invalid_merge,
                          entry("$bq:<<", integer("1"))));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(merges_chain_through_already_dereferenced_targets, Tree, documents) {
    BOOST_TEST(
        dereferences_to("a: &a {x: 1}\nb: &b {<<: *a, y: 2}\nc: {<<: *b, z: 3}\n",
                        bq::make_tree<Tree>({
                            {"a", {{"x", typed<Tree>("1", "int")}}},
                            {"b", {{"x", typed<Tree>("1", "int")}, {"y", typed<Tree>("2", "int")}}},
                            {"c",
                             {{"x", typed<Tree>("1", "int")},
                              {"y", typed<Tree>("2", "int")},
                              {"z", typed<Tree>("3", "int")}}},
                        })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(anchors_inside_a_mapping_rebuilt_by_a_merge_stay_usable, Tree,
                              documents) {
    BOOST_TEST(dereferences_to("b: &b {x: 1}\nm: {<<: *b, k: &v [v], j: *v}\nl: *v\n"
                               "n: {o: &o {p: q}, <<: *o}\nr: *o\n",
                               bq::make_tree<Tree>({
                                   {"b", {{"x", typed<Tree>("1", "int")}}},
                                   {"m",
                                    {{"x", typed<Tree>("1", "int")},
                                     {"k", {{bq::self, "$bq:[]"}, {"", "v"}}},
                                     {"j", {{bq::self, "$bq:[]"}, {"", "v"}}}}},
                                   {"l", {{bq::self, "$bq:[]"}, {"", "v"}}},
                                   {"n", {{"o", {{"p", "q"}}}, {"p", "q"}}},
                                   {"r", {{"p", "q"}}},
                               })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_inline_anchored_merge_value_serves_later_aliases, Tree,
                              documents) {
    BOOST_TEST(dereferences_to("a: {<<: &m {x: y}, z: w}\nb: *m\nc: {<<: [&n {s: t}]}\nd: *n\n"
                               "e: {<<: &q [{u: v}]}\nf: *q\n",
                               bq::make_tree<Tree>({
                                   {"a", {{"x", "y"}, {"z", "w"}}},
                                   {"b", {{"x", "y"}}},
                                   {"c", {{"s", "t"}}},
                                   {"d", {{"s", "t"}}},
                                   {"e", {{"u", "v"}}},
                                   {"f", {{bq::self, "$bq:[]"}, {"", {{"u", "v"}}}}},
                               })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(limits_count_the_result_with_copies_and_merges, Tree, documents) {
    auto const leaf = [](std::string_view text) {
        return bq::make_tree<Tree>({{bq::self, std::string(text)}});
    };
    auto const bomb = interop_read<Tree>("a: &a [x, x, x, x, x, x, x, x, x, x]\n"
                                         "b: &b [*a, *a, *a, *a, *a, *a, *a, *a, *a, *a]\n"
                                         "c: &c [*b, *b, *b, *b, *b, *b, *b, *b, *b, *b]\n"
                                         "d: &d [*c, *c, *c, *c, *c, *c, *c, *c, *c, *c]\n"
                                         "e: &e [*d, *d, *d, *d, *d, *d, *d, *d, *d, *d]\n"
                                         "f: &f [*e, *e, *e, *e, *e, *e, *e, *e, *e, *e]\n"
                                         "g: &g [*f, *f, *f, *f, *f, *f, *f, *f, *f, *f]\n"
                                         "h: &h [*g, *g, *g, *g, *g, *g, *g, *g, *g, *g]\n"
                                         "i: [*h, *h, *h, *h, *h, *h, *h, *h, *h, *h]\n");
    BOOST_TEST(fails_with(bomb, dereference_errc::entry_limit, entry("", leaf("$bq:*d")),
                          {.max_entries = 100000}));
    auto const small = interop_read<Tree>("a: &a [x, y]\nb: *a\n");
    BOOST_TEST(
        bq::format::yaml::dereference(small, {.max_depth = 2, .max_entries = 6}).has_value());
    BOOST_TEST(fails_with(small, dereference_errc::entry_limit, entry("b", leaf("$bq:*a")),
                          {.max_entries = 5}));
    BOOST_TEST(
        fails_with(small, dereference_errc::entry_limit, entry("", leaf("y")), {.max_entries = 2}));
    auto const deep = interop_read<Tree>("a: &a {b: [c]}\nd: [*a]\n");
    BOOST_TEST(bq::format::yaml::dereference(deep, {.max_depth = 4}).has_value());
    BOOST_TEST(fails_with(deep, dereference_errc::depth_limit, entry("", leaf("$bq:*a")),
                          {.max_depth = 3}));
    BOOST_TEST(
        fails_with(deep, dereference_errc::depth_limit, entry("", leaf("c")), {.max_depth = 2}));
    auto const merged = interop_read<Tree>("a: &a {x: 1, y: 2}\nm: {<<: *a}\n");
    BOOST_TEST(
        bq::format::yaml::dereference(merged, {.max_depth = 2, .max_entries = 10}).has_value());
    BOOST_TEST(fails_with(merged, dereference_errc::entry_limit, entry("$bq:<<", leaf("$bq:*a")),
                          {.max_entries = 9}));
    auto const nested = interop_read<Tree>("a: &a {x: 1}\nm: {n: {<<: *a}}\n");
    BOOST_TEST(bq::format::yaml::dereference(nested, {.max_depth = 3}).has_value());
    BOOST_TEST(fails_with(nested, dereference_errc::depth_limit, entry("$bq:<<", leaf("$bq:*a")),
                          {.max_depth = 2}));
    auto const inline_merges = interop_read<Tree>("m: {<<: [{x: 1}, &b {y: 2}], <<: {z: *b}}\n");
    BOOST_TEST(bq::format::yaml::dereference(inline_merges, {.max_depth = 3}).has_value());
    BOOST_TEST(fails_with(inline_merges, dereference_errc::depth_limit, entry("z", leaf("$bq:*b")),
                          {.max_depth = 2}));
}

BOOST_AUTO_TEST_SUITE_END()
