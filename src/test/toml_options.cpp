#include <bq/doc.hpp>
#include <bq/format.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "toml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <expected>
#include <iterator>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>

namespace {

namespace toml = bq::format::toml;

using namespace std::string_view_literals;

using bq::test::documents;

constexpr auto native = bq::profile::native;
constexpr auto interop = bq::profile::interop;

// Writes the Document and checks that our reader reads the same Document back.
template <class Profile, class Tree>
std::string round_trip(Tree const& tree, Profile profile, toml::write_options const& options) {
    auto const text = bq::test::toml::write_text(tree, profile, options);
    BOOST_TEST_REQUIRE(text.has_value());
    auto const back = bq::toml.read<Tree>(*text, profile);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *text);
    return *text;
}

// Interop marks an array with a `$bq:[]` Descriptor, so a Document with arrays comes in two
// forms that write the same text.
template <class Tree>
std::string both_profiles(Tree const& native_tree, Tree const& interop_tree,
                          toml::write_options const& options) {
    auto const native_text = round_trip(native_tree, native, options);
    auto const interop_text = round_trip(interop_tree, interop, options);
    BOOST_TEST(native_text == interop_text);
    return native_text;
}

template <class Tree>
std::string both_profiles(Tree const& tree, toml::write_options const& options) {
    return both_profiles(tree, tree, options);
}

template <class Profile, class Tree>
bool fails_with_invalid_option(Tree const& tree, Profile profile,
                               toml::write_options const& options) {
    std::string text;
    auto const result = bq::toml.write(
        tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), profile,
        options);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == toml::write_errc::invalid_option));
    BOOST_TEST(bq::test::matches_only(result.error().code, bq::format::errc::invalid_value));
    BOOST_TEST(result.error().offset == 0u);
    BOOST_TEST(text.empty());
    return result.error().code == toml::write_errc::invalid_option && text.empty();
}

template <class Tree>
bool fails_with_invalid_option_in_both(Tree const& tree, toml::write_options const& options) {
    return fails_with_invalid_option(tree, native, options) &&
           fails_with_invalid_option(tree, interop, options);
}

template <class Tree>
Tree member(std::string_view text) {
    return bq::make_tree<Tree>({{"k", std::string(text)}});
}

template <class Tree>
Tree array_member(bool interop_form, std::initializer_list<std::string_view> elements) {
    auto tree = bq::make_tree<Tree>({{"a", {}}});
    auto& array = tree.children().begin()->second;
    if (interop_form) {
        array = bq::make_tree<Tree>({{bq::self, "$bq:[]"}});
    }
    for (auto const element : elements) {
        array.children().emplace_back("", bq::make_tree<Tree>({{bq::self, std::string(element)}}));
    }
    return tree;
}

template <class Tree>
std::string array_written(std::initializer_list<std::string_view> elements,
                          toml::write_options const& options) {
    return both_profiles(array_member<Tree>(false, elements), array_member<Tree>(true, elements),
                         options);
}

} // namespace

BOOST_AUTO_TEST_SUITE(toml_options)

BOOST_AUTO_TEST_CASE_TEMPLATE(line_width_sets_the_content_bytes_of_a_wrapped_line, Tree,
                              documents) {
    BOOST_TEST(both_profiles(member<Tree>(std::string(25, '#')), {.line_width = 10}) ==
               "k = \"\"\"\n##########\\\n##########\\\n#####\"\"\"\n");
    BOOST_TEST(both_profiles(member<Tree>(std::string(25, '#')), {.line_width = 6}) ==
               "k = \"\"\"\n######\\\n######\\\n######\\\n######\\\n#\"\"\"\n");
    auto const long_text = std::string(200, '#');
    BOOST_TEST(both_profiles(member<Tree>(long_text), {.line_width = 0}) ==
               "k = \"" + long_text + "\"\n");
    BOOST_TEST(both_profiles(member<Tree>(long_text + "\n" + long_text), {.line_width = 0}) ==
               "k = \"\"\"\n" + long_text + "\n" + long_text + "\"\"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_width_sets_the_one_line_array_limit, Tree, documents) {
    BOOST_TEST(array_written<Tree>({"x", "y"}, {.line_width = 14}) == "a = [\"x\", \"y\"]\n");
    BOOST_TEST(array_written<Tree>({"x", "y"}, {.line_width = 13}) ==
               "a = [\n  \"x\",\n  \"y\",\n]\n");
    auto const element = std::string(100, 'x');
    BOOST_TEST(array_written<Tree>({element, element}, {.line_width = 0}) ==
               "a = [\"" + element + "\", \"" + element + "\"]\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_width_below_one_escape_is_an_invalid_option, Tree, documents) {
    auto const tree = member<Tree>("x");
    BOOST_TEST(fails_with_invalid_option_in_both(tree, {.line_width = 1}));
    BOOST_TEST(fails_with_invalid_option_in_both(tree, {.line_width = 5}));
    BOOST_TEST(fails_with_invalid_option_in_both(tree, {.line_width = 9, .ascii = true}));
    BOOST_TEST(round_trip(member<Tree>("\x01#"), interop, {.line_width = 6}) ==
               "k = \"\"\"\n\\u0001\\\n#\"\"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(base64_line_width_sets_the_native_binary_line_length, Tree,
                              documents) {
    auto const bytes = std::string(12, '\xFF');
    BOOST_TEST(round_trip(member<Tree>(bytes), native, {.base64_line_width = 8}) ==
               "k = { \"$b64\" = '''\n////////\n////////''' }\n");
    BOOST_TEST(round_trip(member<Tree>(bytes), native, {.base64_line_width = 16}) ==
               "k = { \"$b64\" = \"////////////////\" }\n");
    auto const large = std::string(300, '\xFF');
    BOOST_TEST(round_trip(member<Tree>(large), native, {.base64_line_width = 0}) ==
               "k = { \"$b64\" = \"" + std::string(400, '/') + "\" }\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_base64_line_width_not_a_multiple_of_4_is_an_invalid_option, Tree,
                              documents) {
    for (std::size_t const width : {1u, 6u, 77u}) {
        BOOST_TEST(
            fails_with_invalid_option_in_both(member<Tree>("x"), {.base64_line_width = width}));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_selects_native_text_or_base64, Tree, documents) {
    BOOST_TEST(round_trip(member<Tree>("hello"), native, {.text_limit = 5}) == "k = \"hello\"\n");
    BOOST_TEST(round_trip(member<Tree>("hello"), native, {.text_limit = 4}) ==
               "k = { \"$b64\" = \"aGVsbG8\" }\n");
    auto const large = std::string(20000, '#');
    BOOST_TEST(round_trip(member<Tree>(large), native, {.line_width = 0, .text_limit = 0}) ==
               "k = \"" + large + "\"\n");
    BOOST_TEST(round_trip(member<Tree>(large), native, {}).starts_with("k = { \"$b64\""));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_has_no_effect_in_interop, Tree, documents) {
    BOOST_TEST(round_trip(member<Tree>("hello"), interop, {.text_limit = 4}) == "k = \"hello\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indent_sets_the_indent_of_multi_line_array_elements, Tree,
                              documents) {
    auto const element = std::string(70, 'x');
    BOOST_TEST(array_written<Tree>({element, element}, {.indent = 4}) ==
               "a = [\n    \"" + element + "\",\n    \"" + element + "\",\n]\n");
    BOOST_TEST(array_written<Tree>({element, element}, {.indent = 0}) ==
               "a = [\n\"" + element + "\",\n\"" + element + "\",\n]\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(multiline_arrays_writes_every_array_on_several_lines, Tree,
                              documents) {
    BOOST_TEST(array_written<Tree>({"x", "y"}, {.multiline_arrays = true}) ==
               "a = [\n  \"x\",\n  \"y\",\n]\n");
    BOOST_TEST(round_trip(array_member<Tree>(true, {}), interop, {.multiline_arrays = true}) ==
               "a = []\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(compact_drops_the_spaces_around_separators, Tree, documents) {
    auto const native_tree = bq::make_tree<Tree>(
        {{"k", "v"}, {"a", {{"", "x"}, {"", "y"}}}, {"c", {{"x", "1"}, {"y", "2"}}}, {"s", "v"}});
    auto const interop_tree =
        bq::make_tree<Tree>({{"k", "v"},
                             {"a", {{bq::self, "$bq:[]"}, {"", "x"}, {"", "y"}}},
                             {"c", {{bq::self, "$bq:{}"}, {"x", "1"}, {"y", "2"}}},
                             {"s", "v"}});
    BOOST_TEST(both_profiles(native_tree, interop_tree, {.compact = true}) ==
               "k=\"v\"\na=[\"x\",\"y\"]\nc={x=\"1\",y=\"2\"}\ns=\"v\"\n");
    BOOST_TEST(round_trip(member<Tree>("\xFF"), native, {.compact = true}) ==
               "k={\"$b64\"=\"/w\"}\n");
    BOOST_TEST(array_written<Tree>({"x"}, {.multiline_arrays = true, .compact = true}) ==
               "a=[\n  \"x\",\n]\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(literal_strings_writes_text_that_needs_no_escape_as_literal, Tree,
                              documents) {
    BOOST_TEST(both_profiles(member<Tree>("C:\\dir\\\"x\"\t\xC3\xA9"), {.literal_strings = true}) ==
               "k = 'C:\\dir\\\"x\"\t\xC3\xA9'\n");
    BOOST_TEST(both_profiles(member<Tree>("it's"), {.literal_strings = true}) == "k = \"it's\"\n");
    BOOST_TEST(round_trip(member<Tree>("a\x01"), interop, {.literal_strings = true}) ==
               "k = \"a\\u0001\"\n");
    auto const long_text = std::string(200, '\\');
    BOOST_TEST(both_profiles(member<Tree>(long_text), {.literal_strings = true}) ==
               "k = '" + long_text + "'\n");
    BOOST_TEST(both_profiles(bq::make_tree<Tree>({{"a b", "x"}}), {.literal_strings = true}) ==
               "\"a b\" = 'x'\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(literal_strings_writes_multi_line_text_as_a_multi_line_literal, Tree,
                              documents) {
    BOOST_TEST(both_profiles(member<Tree>("a\\\n'b'\n"), {.literal_strings = true}) ==
               "k = \'\'\'\na\\\n'b'\n\'\'\'\n");
    BOOST_TEST(both_profiles(member<Tree>("\nx"), {.literal_strings = true}) ==
               "k = \'\'\'\n\nx\'\'\'\n");
    BOOST_TEST(both_profiles(member<Tree>("a\n\'\'\'"), {.literal_strings = true}) ==
               "k = \"\"\"\na\n\'\'\'\"\"\"\n");
    BOOST_TEST(both_profiles(member<Tree>("a\nb'"), {.literal_strings = true}) ==
               "k = \"\"\"\na\nb'\"\"\"\n");
    BOOST_TEST(both_profiles(member<Tree>("a\r\nb"), {.literal_strings = true}) ==
               "k = \"\"\"\na\\r\nb\"\"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_escapes_non_ascii_text_and_keys, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"\xC3\xA9", "\xC3\xA9\xF0\x9F\x98\x80"}});
    BOOST_TEST(both_profiles(tree, {.ascii = true}) == "\"\\u00E9\" = \"\\u00E9\\U0001F600\"\n");
    BOOST_TEST(both_profiles(tree, {.literal_strings = true, .ascii = true}) ==
               "\"\\u00E9\" = \"\\u00E9\\U0001F600\"\n");
    BOOST_TEST(both_profiles(member<Tree>("\xC3\xA9\n"), {.ascii = true}) ==
               "k = \"\"\"\n\\u00E9\n\"\"\"\n");
    auto const section = bq::make_tree<Tree>({{"\xC3\xA9", {{"x", "1"}}}});
    BOOST_TEST(round_trip(section, native, {.ascii = true}) == "[\"\\u00E9\"]\nx = \"1\"\n");
    BOOST_TEST(
        round_trip(member<Tree>("\xF0\x9F\x98\x80#"), native, {.line_width = 10, .ascii = true}) ==
        "k = \"\"\"\n\\U0001F600\\\n#\"\"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(dotted_tables_writes_a_table_before_a_scalar_as_dotted_keys, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"c", {{"x", "1"}, {"d", {{"y", "2"}}}, {"a", {{"", "p"}}}}}, {"s", "v"}});
    BOOST_TEST(round_trip(tree, native, {}) ==
               "c = { x = \"1\", d = { y = \"2\" }, a = [\"p\"] }\ns = \"v\"\n");
    BOOST_TEST(round_trip(tree, native, {.dotted_tables = true}) ==
               "c.x = \"1\"\nc.d.y = \"2\"\nc.a = [\"p\"]\ns = \"v\"\n");
    auto const trailing = bq::make_tree<Tree>({{"s", "v"}, {"t", {{"x", "1"}}}});
    BOOST_TEST(round_trip(trailing, native, {.dotted_tables = true}) ==
               "s = \"v\"\n\n[t]\nx = \"1\"\n");
    auto const table_array = bq::make_tree<Tree>({{"t", {{"", {{"x", "1"}}}}}, {"s", "v"}});
    BOOST_TEST(round_trip(table_array, native, {.dotted_tables = true}) ==
               "t = [\n  { x = \"1\" },\n]\ns = \"v\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(dotted_tables_applies_in_interop_only_to_unmarked_tables, Tree,
                              documents) {
    auto const unmarked =
        bq::make_tree<Tree>({{"c", {{"x", "1"}, {"d", {{"y", "2"}}}}}, {"s", "v"}});
    auto const text = bq::test::toml::write_text(unmarked, interop, {.dotted_tables = true});
    BOOST_TEST_REQUIRE(text.has_value());
    BOOST_TEST(*text == "c.x = \"1\"\nc.d.y = \"2\"\ns = \"v\"\n");
    auto const back = bq::toml.read<Tree>(*text, interop);
    BOOST_TEST_REQUIRE(back.has_value());
    BOOST_TEST((
        *back ==
        bq::make_tree<Tree>(
            {{"c", {{bq::self, "$bq:{.}"}, {"x", "1"}, {"d", {{bq::self, "$bq:{.}"}, {"y", "2"}}}}},
             {"s", "v"}})));
    auto const marked =
        bq::make_tree<Tree>({{"c", {{bq::self, "$bq:{}"}, {"x", "1"}}}, {"s", "v"}});
    BOOST_TEST(round_trip(marked, interop, {.dotted_tables = true}) ==
               "c = { x = \"1\" }\ns = \"v\"\n");
    auto const in_inline_table =
        bq::make_tree<Tree>({{"c", {{bq::self, "$bq:{}"}, {"d", {{"x", "1"}}}}}, {"s", "v"}});
    auto const inline_text =
        bq::test::toml::write_text(in_inline_table, interop, {.dotted_tables = true});
    BOOST_TEST_REQUIRE(inline_text.has_value());
    BOOST_TEST(*inline_text == "c = { d = { x = \"1\" } }\ns = \"v\"\n");
}

BOOST_AUTO_TEST_CASE(the_toml_base_writes_with_its_settings) {
    namespace mux = bq::format::mux;
    auto const& base = toml::mux_base();
    auto const write = [&](bq::doc const& settings) {
        std::stringbuf buffer;
        mux::text_sink sink(buffer);
        auto const result = base.write(
            {bq::make_doc({{"k", "v"}, {"a", {{"", "x"}}}}), *base.profiles()[0], settings}, sink);
        return result ? std::expected<std::string, mux::error>(buffer.str())
                      : std::expected<std::string, mux::error>(std::unexpected(result.error()));
    };
    auto const text =
        write(bq::make_doc({{"compact", "true"}, {"multiline_arrays", "true"}, {"indent", "4"}}));
    BOOST_TEST_REQUIRE(text.has_value());
    BOOST_TEST(*text == "k=\"v\"\na=[\n    \"x\",\n]\n");

    auto const invalid = write(bq::make_doc({{"base64_line_width", "6"}}));
    BOOST_TEST_REQUIRE(!invalid.has_value());
    BOOST_TEST((invalid.error().code == toml::write_errc::invalid_option));
    BOOST_TEST(bq::test::matches_only(invalid.error().code, bq::format::errc::invalid_value));
    BOOST_TEST(invalid.error().offset == 0u);
}

BOOST_AUTO_TEST_SUITE_END()
