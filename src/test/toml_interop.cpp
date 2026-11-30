#include <bq/doc.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "toml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::toml::reads_as;
using bq::test::toml::write_text;

constexpr auto interop = bq::profile::interop;

template <class Tree>
bool writes_as(Tree const& tree, std::string_view expected) {
    auto const result = write_text(tree, interop);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(*result == expected);
    auto const back = bq::toml.read<Tree>(*result, interop);
    return *result == expected && back.has_value() && *back == tree;
}

template <class Tree>
bool fails_with(Tree const& tree, bq::format::toml::write_errc errc, void const* failing) {
    auto const result = write_text(tree, interop);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == errc));
    BOOST_TEST(result.error().tree == failing);
    return result.error().code == errc && result.error().tree == failing;
}

template <class Tree>
Tree const& child(Tree const& tree, std::string_view key) {
    return std::ranges::find(tree.children(), key,
                             [](auto const& entry) { return std::string_view(entry.first); })
        ->second;
}

constexpr auto invalid_value = bq::format::toml::write_errc::invalid_value;
constexpr auto invalid_text = bq::format::toml::write_errc::invalid_text;

} // namespace

BOOST_AUTO_TEST_SUITE(toml_interop)

BOOST_AUTO_TEST_CASE_TEMPLATE(each_scalar_type_reads_with_its_exact_token, Tree, documents) {
    BOOST_TEST(reads_as("a = 0x1F\nb = +inf\nc = true\nd = 1979-05-27t07:32:00z\n"
                        "e = 1979-05-27 07:32:00.5\nf = 1979-05-27\ng = 07:32:00.123456789\n",
                        bq::make_tree<Tree>({
                            {"a", {{bq::self, "0x1F"}, {"$bq:t", "int"}}},
                            {"b", {{bq::self, "+inf"}, {"$bq:t", "float"}}},
                            {"c", {{bq::self, "true"}, {"$bq:t", "bool"}}},
                            {"d", {{bq::self, "1979-05-27t07:32:00z"}, {"$bq:t", "datetime"}}},
                            {"e", {{bq::self, "1979-05-27 07:32:00.5"}, {"$bq:t", "datetime"}}},
                            {"f", {{bq::self, "1979-05-27"}, {"$bq:t", "date"}}},
                            {"g", {{bq::self, "07:32:00.123456789"}, {"$bq:t", "time"}}},
                        }),
                        interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_of_every_style_are_untyped_leaves, Tree, documents) {
    BOOST_TEST(reads_as("a = \"1\"\nb = 'x'\nc = \"\"\"\ny\"\"\"\nd = '''z'''\n",
                        bq::make_tree<Tree>({{"a", "1"}, {"b", "x"}, {"c", "y"}, {"d", "z"}}),
                        interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_is_a_described_sequence, Tree, documents) {
    BOOST_TEST(
        reads_as("a = [1, \"x\"]\n",
                 bq::make_tree<Tree>({{"a",
                                       {{bq::self, "$bq:[]"},
                                        {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                                        {bq::append(""sv), "x"}}}}),
                 interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_table_style_reads_as_a_container_descriptor, Tree, documents) {
    BOOST_TEST(reads_as(R"(i = { k = "1" }
e = {}
d.k = "2"
a = []

[h]
k = "3"

[s]

[s.t]
k = "4"

[p.q]
k = "5"

[[r]]
k = "6"

[[r]]
)",
                        bq::make_tree<Tree>({
                            {"i", {{bq::self, "$bq:{}"}, {"k", "1"}}},
                            {"e", {{bq::self, "$bq:{}"}}},
                            {"d", {{bq::self, "$bq:{.}"}, {"k", "2"}}},
                            {"a", {{bq::self, "$bq:[]"}}},
                            {"h", {{"k", "3"}}},
                            {"s", {{bq::self, "$bq:{[]}"}, {"t", {{"k", "4"}}}}},
                            {"p", {{"q", {{"k", "5"}}}}},
                            {"r",
                             {{bq::self, "$bq:[[]]"},
                              {bq::append(""sv), {{"k", "6"}}},
                              {bq::append(""sv), {{bq::self, "$bq:{[]}"}}}}},
                        }),
                        interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_key_or_string_gains_one_dollar_on_read, Tree, documents) {
    BOOST_TEST(reads_as(R"("$bq:x" = "$bq:a"
"$$bq:x" = "$$bq:a"
"$bq" = "$bq"
"$x" = "$$x"
"$b64" = "AAE"
)",
                        bq::make_tree<Tree>({
                            {"$$bq:x", "$$bq:a"},
                            {"$$$bq:x", "$$$bq:a"},
                            {"$bq", "$bq"},
                            {"$x", "$$x"},
                            {"$b64", "AAE"},
                        }),
                        interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_differ_only_in_dollars_stay_distinct, Tree, documents) {
    BOOST_TEST(reads_as("\"$x\" = \"1\"\n\"$$x\" = \"2\"\n",
                        bq::make_tree<Tree>({{"$x", "1"}, {"$$x", "2"}}), interop));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_type_attribute_counts_as_an_entry, Tree, documents) {
    auto const text = "a = 1\n"sv;
    BOOST_TEST(bq::toml.read<Tree>(text, interop, {.max_entries = 3}).has_value());
    auto const failed = bq::toml.read<Tree>(text, interop, {.max_entries = 2});
    BOOST_TEST_REQUIRE(!failed.has_value());
    BOOST_TEST((failed.error().code == bq::format::toml::read_errc::entry_limit));
    BOOST_TEST(failed.error().offset == 4u);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(typed_leaves_write_their_token_and_text_writes_a_string, Tree,
                              documents) {
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({
                      {"a", {{bq::self, "0x1F"}, {"$bq:t", "int"}}},
                      {"b", {{bq::self, "-nan"}, {"$bq:t", "float"}}},
                      {"c", {{bq::self, "false"}, {"$bq:t", "bool"}}},
                      {"d", {{bq::self, "1979-05-27T07:32:00-07:00"}, {"$bq:t", "datetime"}}},
                      {"e", {{bq::self, "1979-05-27"}, {"$bq:t", "date"}}},
                      {"f", {{bq::self, "07:32:00"}, {"$bq:t", "time"}}},
                      {"g", "text"},
                  }),
                  "a = 0x1F\nb = -nan\nc = false\nd = 1979-05-27T07:32:00-07:00\n"
                  "e = 1979-05-27\nf = 07:32:00\ng = \"text\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(missing_seconds_are_written_as_zero, Tree, documents) {
    auto const written =
        write_text(bq::make_tree<Tree>({
                       {"a", {{bq::self, "07:32"}, {"$bq:t", "time"}}},
                       {"b", {{bq::self, "1979-05-27T07:32Z"}, {"$bq:t", "datetime"}}},
                       {"c", {{bq::self, "1979-05-27 07:32"}, {"$bq:t", "datetime"}}},
                   }),
                   interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == "a = 07:32:00\nb = 1979-05-27T07:32:00Z\nc = 1979-05-27 07:32:00\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_token_that_does_not_lex_as_its_type_is_invalid, Tree, documents) {
    for (auto const& [token, type] : {std::pair{"0x"sv, "int"sv},
                                      {"1.5"sv, "int"sv},
                                      {"1979-13-01"sv, "date"sv},
                                      {"1979-05-27"sv, "datetime"sv},
                                      {"07:32:00"sv, "date"sv},
                                      {"True"sv, "bool"sv},
                                      {".inf"sv, "float"sv},
                                      {"Infinity"sv, "float"sv},
                                      {"$bq:*a"sv, "int"sv},
                                      {"07:32.5"sv, "time"sv},
                                      {""sv, "int"sv}}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, token}, {"$bq:t", type}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(tree, "a")), token << " " << type);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(names_of_other_formats_are_invalid, Tree, documents) {
    for (auto const type : {"uint8"sv, "float16"sv, "num"sv, "null"sv, "bin"sv, "binary"sv,
                            "timestamp"sv, "!local"sv}) {
        auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", type}}}});
        BOOST_TEST(fails_with(tree, invalid_value, &child(child(tree, "a"), "$bq:t")), type);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_faulty_attribute_in_key_order_is_the_failure_node, Tree,
                              documents) {
    auto const extension_then_anchor =
        bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:x", "1"}, {"$bq:a", "p"}}}});
    BOOST_TEST(fails_with(extension_then_anchor, invalid_value,
                          &child(child(extension_then_anchor, "a"), "$bq:x")));
    auto const empty_type_then_anchor =
        bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", ""}, {"$bq:a", "p"}}}});
    BOOST_TEST(fails_with(empty_type_then_anchor, invalid_value,
                          &child(child(empty_type_then_anchor, "a"), "$bq:t")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(str_is_untyped_text, Tree, documents) {
    auto const written =
        write_text(bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:t", "str"}}}}), interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == "a = \"1\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(other_annotations_are_invalid, Tree, documents) {
    auto const extension = bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:x", "y"}}}});
    BOOST_TEST(fails_with(extension, invalid_value, &child(child(extension, "a"), "$bq:x")));
    auto const anchor = bq::make_tree<Tree>({{"a", {{bq::self, "1"}, {"$bq:a", "y"}}}});
    BOOST_TEST(fails_with(anchor, invalid_value, &child(child(anchor, "a"), "$bq:a")));
    auto const alias = bq::make_tree<Tree>({{"a", "$bq:*y"}});
    BOOST_TEST(fails_with(alias, invalid_value, &child(alias, "a")));
    auto const alias_key = bq::make_tree<Tree>({{"$bq:*y", "1"}});
    BOOST_TEST(fails_with(alias_key, invalid_value, &child(alias_key, "$bq:*y")));
    auto const typed_value_key = bq::make_tree<Tree>({{"t", {{"$bq:(int)1", "x"}}}});
    BOOST_TEST(fails_with(typed_value_key, invalid_value,
                          &child(child(typed_value_key, "t"), "$bq:(int)1")));
    auto const merge_key = bq::make_tree<Tree>({{"$bq:<<", {{"a", "1"}}}});
    BOOST_TEST(fails_with(merge_key, invalid_value, &child(merge_key, "$bq:<<")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_root_must_be_an_unmarked_mapping, Tree, documents) {
    BOOST_TEST(*write_text(Tree(), interop) == "");
    auto const sequence = bq::make_tree<Tree>({{bq::self, "$bq:[]"}, {bq::append(""sv), "x"}});
    BOOST_TEST(fails_with(sequence, invalid_value, &sequence));
    auto const scalar = bq::make_tree<Tree>({{bq::self, "x"}});
    BOOST_TEST(fails_with(scalar, invalid_value, &scalar));
    auto const described = bq::make_tree<Tree>({{bq::self, "$bq:{}"}, {"a", "x"}});
    BOOST_TEST(fails_with(described, invalid_value, &described));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_keys_and_payloads_beside_children_are_invalid, Tree,
                              documents) {
    auto const repeated =
        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}});
    auto const second = std::ranges::next(std::ranges::begin(repeated.children()), 2);
    BOOST_TEST(fails_with(repeated, invalid_value, &second->second));
    auto const beside = bq::make_tree<Tree>({{"t", {{bq::self, "p"}, {"a", "1"}}}});
    BOOST_TEST(fails_with(beside, invalid_value, &child(beside, "t")));
    auto const qualified = bq::make_tree<Tree>({{"t", {{bq::self, "$bq:{x}"}, {"a", "1"}}}});
    BOOST_TEST(fails_with(qualified, invalid_value, &child(qualified, "t")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_keyed_sequence_element_is_invalid, Tree, documents) {
    auto const tree =
        bq::make_tree<Tree>({{"a", {{bq::self, "$bq:[]"}, {bq::append(""sv), "x"}, {"k", "y"}}}});
    BOOST_TEST(fails_with(tree, invalid_value, &child(child(tree, "a"), "k")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_reserved_key_or_string_loses_one_dollar_on_write, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({
                             {"$$bq:x", "$$bq:a"},
                             {"$$$bq:x", "$$$bq:a"},
                             {"$x", "$$x"},
                         }),
                         "\"$bq:x\" = \"$bq:a\"\n\"$$bq:x\" = \"$$bq:a\"\n\"$x\" = \"$$x\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_that_is_not_utf8_is_invalid_text, Tree, documents) {
    auto const value = bq::make_tree<Tree>({{"a", "\xFF"}});
    BOOST_TEST(fails_with(value, invalid_text, &child(value, "a")));
    auto const key = bq::make_tree<Tree>({{"\xC3", "x"}});
    BOOST_TEST(fails_with(key, invalid_text, &child(key, "\xC3")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(controls_are_unicode_escapes, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({{"a", "\x01\x7F\x1B\t\xC2\x80"}}),
                         "a = \"\\u0001\\u007F\\u001B\\t\xC2\x80\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(toml_1_1_input_reads_and_is_written_as_toml_1_0, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"e", "\x1B"
              "A"},
        {"t", {{bq::self, "07:32"}, {"$bq:t", "time"}}},
        {"d", {{bq::self, "1979-05-27 07:32"}, {"$bq:t", "datetime"}}},
        {"i",
         {{bq::self, "$bq:{}"},
          {"x", {{bq::self, "1"}, {"$bq:t", "int"}}},
          {"y", {{bq::self, "$bq:{}"}, {"z", "2"}}}}},
    });
    BOOST_TEST(reads_as("e = \"\\e\\x41\"\nt = 07:32\nd = 1979-05-27 07:32\n"
                        "i = { # comment\n  x = 1,\n  y = {\n    z = \"2\",\n  },\n}\n",
                        tree, interop));
    auto const written = write_text(tree, interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == "e = \"\\u001BA\"\nt = 07:32:00\nd = 1979-05-27 07:32:00\n"
                           "i = { x = 1, y = { z = \"2\" } }\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_table_style_round_trips, Tree, documents) {
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({
                      {"a",
                       {{bq::self, "$bq:[]"},
                        {bq::append(""sv), {{bq::self, "1"}, {"$bq:t", "int"}}},
                        {bq::append(""sv), "x"}}},
                      {"e", {{bq::self, "$bq:[]"}}},
                      {"i", {{bq::self, "$bq:{}"}, {"k", {{bq::self, "true"}, {"$bq:t", "bool"}}}}},
                      {"z", "last"},
                      {"t", {{"u", "1"}, {"v", {{"w", "2"}}}}},
                      {"r",
                       {{bq::self, "$bq:[[]]"},
                        {bq::append(""sv), {{"n", "1"}}},
                        {bq::append(""sv), {{"n", "2"}}}}},
                  }),
                  "a = [1, \"x\"]\ne = []\ni = { k = true }\nz = \"last\"\n\n[t]\nu = \"1\"\n"
                  "\n[t.v]\nw = \"2\"\n\n[[r]]\nn = \"1\"\n\n[[r]]\nn = \"2\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(inline_styles_never_become_sections, Tree, documents) {
    BOOST_TEST(
        writes_as(bq::make_tree<Tree>({
                      {"i", {{bq::self, "$bq:{}"}, {"k", "1"}}},
                      {"e", {{bq::self, "$bq:{}"}}},
                      {"a",
                       {{bq::self, "$bq:[]"},
                        {bq::append(""sv), {{bq::self, "$bq:{}"}, {"n", "1"}}},
                        {bq::append(""sv), {{bq::self, "$bq:{}"}, {"n", "2"}}}}},
                  }),
                  "i = { k = \"1\" }\ne = {}\na = [\n  { n = \"1\" },\n  { n = \"2\" },\n]\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_dotted_table_writes_dotted_keys, Tree, documents) {
    BOOST_TEST(writes_as(
        bq::make_tree<Tree>({
            {"d",
             {{bq::self, "$bq:{.}"},
              {"k", "1"},
              {"e", {{bq::self, "$bq:{.}"}, {"f", {{bq::self, "2"}, {"$bq:t", "int"}}}}},
              {"i", {{bq::self, "$bq:{}"}, {"j", "3"}}}}},
            {"t", {{bq::self, "$bq:{}"}, {"u", {{bq::self, "$bq:{.}"}, {"v", "4"}}}, {"w", "5"}}},
        }),
        "d.k = \"1\"\nd.e.f = 2\nd.i = { j = \"3\" }\nt = { u.v = \"4\", w = \"5\" }\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_table_without_pairs_writes_its_header, Tree, documents) {
    BOOST_TEST(writes_as(bq::make_tree<Tree>({
                             {"s", {{bq::self, "$bq:{[]}"}, {"t", {{"k", "1"}}}}},
                             {"e", {{bq::self, "$bq:{[]}"}}},
                             {"r",
                              {{bq::self, "$bq:[[]]"},
                               {bq::append(""sv), {{bq::self, "$bq:{[]}"}}},
                               {bq::append(""sv), {{"k", "2"}}}}},
                         }),
                         "[s]\n\n[s.t]\nk = \"1\"\n\n[e]\n\n[[r]]\n\n[[r]]\nk = \"2\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_style_the_position_does_not_allow_falls_back, Tree, documents) {
    auto const written = write_text(
        bq::make_tree<Tree>({
            {"s", {{bq::self, "$bq:{[]}"}, {"k", "1"}}},
            {"e", {{bq::self, "$bq:{[]}"}}},
            {"u", {{"k", "2"}}},
            {"r",
             {{bq::self, "$bq:[[]]"}, {bq::append(""sv), {{"n", "3"}}}, {bq::append(""sv), "x"}}},
            {"d", {{bq::self, "$bq:{.}"}, {"k", "4"}, {"t", {{"u", "5"}}}}},
            {"o", {{bq::self, "$bq:{.}"}}},
            {"z", "last"},
            {"f", {{bq::self, "$bq:{.}"}, {"k", "6"}, {"t", {{"u", "7"}}}}},
        }),
        interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == "s = { k = \"1\" }\ne = {}\nu = { k = \"2\" }\n"
                           "r = [\n  { n = \"3\" },\n  \"x\",\n]\n"
                           "d = { k = \"4\", t = { u = \"5\" } }\no = {}\nz = \"last\"\n"
                           "\n[f]\nk = \"6\"\n\n[f.t]\nu = \"7\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(out_of_order_tables_and_dotted_keys_are_grouped, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"p",
         {{bq::self, "$bq:{.}"},
          {"q", {{bq::self, "1"}, {"$bq:t", "int"}}},
          {"s", {{bq::self, "3"}, {"$bq:t", "int"}}}}},
        {"r", {{bq::self, "2"}, {"$bq:t", "int"}}},
        {"a", {{"x", "4"}, {"c", {{"z", "6"}}}}},
        {"b", {{"y", "5"}}},
    });
    BOOST_TEST(reads_as("p.q = 1\nr = 2\np.s = 3\n\n[a]\nx = \"4\"\n\n[b]\ny = \"5\"\n\n"
                        "[a.c]\nz = \"6\"\n",
                        tree, interop));
    BOOST_TEST(writes_as(tree, "p.q = 1\np.s = 3\nr = 2\n\n[a]\nx = \"4\"\n\n[a.c]\nz = \"6\"\n"
                               "\n[b]\ny = \"5\"\n"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_pyproject_file_round_trips_byte_for_byte, Tree, documents) {
    auto const text = R"([build-system]
requires = ["hatchling>=1.18"]
build-backend = "hatchling.build"

[project]
name = "demo-app"
version = "0.3.1"
description = "A small demo application"
readme = "README.md"
requires-python = ">=3.10"
license = { text = "MIT" }
authors = [
  { name = "Ada Lovelace", email = "ada@example.org" },
]
dependencies = [
  "httpx>=0.27",
  "pydantic>=2.6",
  "rich>=13.7",
  "typer>=0.12",
  "tomli>=2.0; python_version < '3.11'",
  "platformdirs>=4.2",
]

[project.optional-dependencies]
dev = ["pytest>=8", "pytest-cov>=5", "ruff>=0.4", "mypy>=1.10"]

[project.scripts]
demo = "demo_app.cli:main"

[tool.ruff]
line-length = 100
target-version = "py310"

[tool.ruff.lint]
select = ["E", "F", "I", "UP"]
ignore = ["E501"]

[tool.pytest.ini_options]
addopts = "-ra -q"
testpaths = ["tests"]

[tool.mypy]
strict = true
warn_unused_ignores = true
)"sv;
    auto const tree = bq::toml.read<Tree>(text, interop);
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const written = write_text(*tree, interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_cargo_file_round_trips_byte_for_byte, Tree, documents) {
    auto const text = R"([package]
name = "demo"
version = "0.1.0"
edition = "2021"
rust-version = "1.74"
authors = ["Ada Lovelace <ada@example.org>"]

[dependencies]
anyhow = "1"
serde = { version = "1.0", features = ["derive"] }
tokio.version = "1.37"
tokio.features = ["macros", "rt-multi-thread"]

[dev-dependencies]
criterion = "0.5"

[[bin]]
name = "demo"
path = "src/main.rs"

[[bin]]
name = "demo-tool"
path = "src/tool.rs"

[profile.release]
lto = true
opt-level = 3
codegen-units = 1
debug = false

[workspace]
members = ["crates/core", "crates/cli"]
)"sv;
    auto const tree = bq::toml.read<Tree>(text, interop);
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const written = write_text(*tree, interop);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(*written == text);
}

BOOST_AUTO_TEST_SUITE_END()
