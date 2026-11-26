#include <bq/doc.hpp>
#include <bq/format/toml/read.hpp>
#include <bq/format/toml/write.hpp>
#include <bq/make_tree.hpp>

#include "json_support.hpp"
#include "toml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::test::documents;

template <class Tree>
std::string toml_text(Tree const& tree) {
    auto const text = bq::test::toml::write_text(tree);
    BOOST_TEST_REQUIRE(text.has_value());
    return *text;
}

template <class Tree>
bool round_trips(Tree const& tree) {
    auto const text = toml_text(tree);
    auto const result = bq::toml::read<Tree>(text);
    if (!result.has_value()) {
        BOOST_TEST_MESSAGE("read fails at " << result.error().offset << " in\n" << text);
        return false;
    }
    if (*result != tree) {
        BOOST_TEST_MESSAGE("read differs from\n" << text);
        return false;
    }
    return true;
}

std::string repeat_text(std::string_view text, std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        out += text;
    }
    return out;
}

} // namespace

BOOST_AUTO_TEST_SUITE(toml_write)

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_root_is_an_empty_file, Tree, documents) {
    BOOST_TEST(toml_text(Tree()) == "");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_payload_is_the_first_line, Tree, documents) {
    BOOST_TEST(toml_text(bq::make_tree<Tree>({{bq::self, "p"}})) == "\"$\" = \"p\"\n");
    BOOST_TEST(toml_text(bq::make_tree<Tree>({{bq::self, "p"}, {"k", "v"}})) ==
               "\"$\" = \"p\"\nk = \"v\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(named_entries_are_key_value_pairs_and_empty_entries_are_empty_strings,
                              Tree, documents) {
    BOOST_TEST(toml_text(bq::make_tree<Tree>({{"name", "barraquito"}, {"empty"}})) ==
               "name = \"barraquito\"\nempty = \"\"\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_root_is_an_items_array, Tree, documents) {
    BOOST_TEST(toml_text(bq::make_tree<Tree>({{bq::append(""sv), "a"}, {bq::append(""sv), "b"}})) ==
               "\"$items\" = [\"a\", \"b\"]\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_with_a_table_element_has_one_element_per_line, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"list",
         {{bq::append(""sv), "1"},
          {bq::append(""sv), {{bq::append(""sv), "2"}}},
          {bq::append(""sv), {{"k", "v"}}}}},
    });
    BOOST_TEST(toml_text(tree) == "list = [\n"
                                  "  \"1\",\n"
                                  "  [\"2\"],\n"
                                  "  { k = \"v\" },\n"
                                  "]\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_scalar_array_up_to_120_bytes_is_one_line, Tree, documents) {
    auto const x112 = std::string(112, 'x');
    auto const at_bound =
        bq::make_tree<Tree>({{"a", {{bq::append(""sv), std::string_view(x112)}}}});
    BOOST_TEST(toml_text(at_bound) == "a = [\"" + x112 + "\"]\n");
    BOOST_TEST(round_trips(at_bound));

    auto const x113 = std::string(113, 'x');
    auto const above_bound =
        bq::make_tree<Tree>({{"a", {{bq::append(""sv), std::string_view(x113)}}}});
    BOOST_TEST(toml_text(above_bound) == "a = [\n  \"" + x113 + "\",\n]\n");
    BOOST_TEST(round_trips(above_bound));

    auto const x103 = std::string(103, 'x');
    auto const three_at_bound = bq::make_tree<Tree>({
        {"a",
         {{bq::append(""sv), std::string_view(x103)}, {bq::append(""sv)}, {bq::append(""sv), "y"}}},
    });
    BOOST_TEST(toml_text(three_at_bound) == "a = [\"" + x103 + "\", \"\", \"y\"]\n");
    BOOST_TEST(round_trips(three_at_bound));

    auto const three_above_bound = bq::make_tree<Tree>({
        {"a",
         {{bq::append(""sv), std::string_view(x103)},
          {bq::append(""sv)},
          {bq::append(""sv), "yy"}}},
    });
    BOOST_TEST(toml_text(three_above_bound) ==
               "a = [\n  \"" + x103 + "\",\n  \"\",\n  \"yy\",\n]\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_scalar_array_with_a_line_feed_or_binary_element_is_multi_line, Tree,
                              documents) {
    auto const line_feed = bq::make_tree<Tree>({{"a", {{bq::append(""sv), "x\ny"}}}});
    BOOST_TEST(toml_text(line_feed) == "a = [\n  \"\"\"\nx\ny\"\"\",\n]\n");
    BOOST_TEST(round_trips(line_feed));

    auto const binary = bq::make_tree<Tree>({{"a", {{bq::append(""sv), "\xFF"}}}});
    BOOST_TEST(toml_text(binary) == "a = [\n  { \"$b64\" = \"/w\" },\n]\n");
    BOOST_TEST(round_trips(binary));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_children_rule_has_its_form, Tree, documents) {
    auto const mapping = bq::make_tree<Tree>({{"t", {{bq::self, "p"}, {"k", "v"}}}});
    BOOST_TEST(toml_text(mapping) == "[t]\n\"$\" = \"p\"\nk = \"v\"\n");
    BOOST_TEST(round_trips(mapping));

    auto const items = bq::make_tree<Tree>({
        {"t", {{bq::self, "p"}, {bq::append("k"sv), "a"}, {bq::append("k"sv), "b"}}},
    });
    BOOST_TEST(toml_text(items) ==
               "[t]\n\"$\" = \"p\"\n\"$key\" = \"k\"\n\"$items\" = [\"a\", \"b\"]\n");
    BOOST_TEST(round_trips(items));

    auto const pairs = bq::make_tree<Tree>({
        {"t", {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
    });
    BOOST_TEST(toml_text(pairs) ==
               "[t]\n\"$pairs\" = [\n  { a = \"1\" },\n  { b = \"2\" },\n  { a = \"3\" },\n]\n");
    BOOST_TEST(round_trips(pairs));

    auto const sequence = bq::make_tree<Tree>({
        {"t", {{bq::append(""sv), "a"}, {bq::append(""sv), {{bq::self, "p"}, {"k", "v"}}}}},
    });
    BOOST_TEST(toml_text(sequence) == "t = [\n  \"a\",\n  { \"$\" = \"p\", k = \"v\" },\n]\n");
    BOOST_TEST(round_trips(sequence));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_start_with_a_dollar_get_one_more, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"$x", "1"}, {"$", "2"}, {"$items", "3"}});
    BOOST_TEST(toml_text(tree) == "\"$$x\" = \"1\"\n\"$$\" = \"2\"\n\"$$items\" = \"3\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(only_names_of_letters_digits_underscores_and_dashes_are_bare, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a-b_C9", "1"},
        {"a b", "2"},
        {"", "3"},
        {"caf\xC3\xA9", "4"},
        {"q\"\\\t\n", "5"},
        {"a.b", "6"},
    });
    BOOST_TEST(toml_text(tree) == "a-b_C9 = \"1\"\n"
                                  "\"a b\" = \"2\"\n"
                                  "\"\" = \"3\"\n"
                                  "\"caf\xC3\xA9\" = \"4\"\n"
                                  "\"q\\\"\\\\\\t\\n\" = \"5\"\n"
                                  "\"a.b\" = \"6\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(strings_escape_quotes_backslashes_and_controls, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"s", "\"\\\b\t\f\r caf\xC3\xA9"}});
    BOOST_TEST(toml_text(tree) == "s = \"\\\"\\\\\\b\\t\\f\\r caf\xC3\xA9\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_with_a_line_feed_is_a_multi_line_string, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"lines", "one\ntwo\n"},
        {"first", "\nx"},
        {"controls", "a\tb\r\n\"\"\"\\"},
    });
    BOOST_TEST(toml_text(tree) == "lines = \"\"\"\none\ntwo\n\"\"\"\n"
                                  "first = \"\"\"\n\nx\"\"\"\n"
                                  "controls = \"\"\"\na\tb\\r\n\\\"\\\"\\\"\\\\\"\"\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_longer_than_120_bytes_wraps_with_a_line_ending_backslash, Tree,
                              documents) {
    auto const a119 = std::string(119, 'a');
    auto const a120 = std::string(120, 'a');
    auto const at_limit = bq::make_tree<Tree>({{"s", std::string_view(a120)}});
    BOOST_TEST(toml_text(at_limit) == "s = \"" + a120 + "\"\n");

    auto const cases = {
        std::pair{a120 + "a", "\"\"\"\n" + a120 + "\\\na\"\"\""},
        std::pair{a120 + " b", "\"\"\"\n" + a119 + "\\\na b\"\"\""},
        std::pair{a120 + "\tb", "\"\"\"\n" + a119 + "\\\na\tb\"\"\""},
        std::pair{a119 + "\"b", "\"\"\"\n" + a119 + "\\\n\\\"b\"\"\""},
        std::pair{a119 + "\xC3\xA9", "\"\"\"\n" + a119 + "\\\n\xC3\xA9\"\"\""},
        std::pair{std::string(130, ' '), "\"\"\"\n" + std::string(130, ' ') + "\"\"\""},
        std::pair{"x\n" + a120 + "b\ny", "\"\"\"\nx\n" + a120 + "\\\nb\ny\"\"\""},
    };
    for (auto const& [text, written] : cases) {
        auto const tree = bq::make_tree<Tree>({{"s", std::string_view(text)}});
        BOOST_TEST(toml_text(tree) == "s = " + written + "\n");
        BOOST_TEST(round_trips(tree));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_up_to_16_kib_is_a_string_and_a_longer_payload_is_binary, Tree,
                              documents) {
    auto const text16384 = std::string(16384, 'x');
    auto const at_limit = bq::make_tree<Tree>({{"s", std::string_view(text16384)}});
    BOOST_TEST(toml_text(at_limit).starts_with("s = \"\"\"\nxxx"));
    BOOST_TEST(round_trips(at_limit));

    auto const text16385 = std::string(16385, 'x');
    auto const above_limit = bq::make_tree<Tree>({{"s", std::string_view(text16385)}});
    BOOST_TEST(toml_text(above_limit).starts_with("s = { \"$b64\" = '''\neHh4"));
    BOOST_TEST(round_trips(above_limit));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_that_is_not_text_is_a_b64_table, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"control", "a\x01"},
        {"delete", "\x7F"},
        {"c1", "\xC2\x80"},
        {"invalid", "\xFF"},
        {"nul", "\x00"sv},
    });
    BOOST_TEST(toml_text(tree) == "control = { \"$b64\" = \"YQE\" }\n"
                                  "delete = { \"$b64\" = \"fw\" }\n"
                                  "c1 = { \"$b64\" = \"woA\" }\n"
                                  "invalid = { \"$b64\" = \"/w\" }\n"
                                  "nul = { \"$b64\" = \"AA\" }\n");
    BOOST_TEST(round_trips(tree));

    auto const beside_children = bq::make_tree<Tree>({{bq::self, "\xFF"}, {"k", "v"}});
    BOOST_TEST(toml_text(beside_children) == "\"$\" = { \"$b64\" = \"/w\" }\nk = \"v\"\n");
    BOOST_TEST(round_trips(beside_children));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_is_not_text_is_a_b64_name, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"\xFE", "v"},
        {"a\x01", "w"},
        {"t", {{"\xFD", {{"k", "x"}}}}},
    });
    BOOST_TEST(toml_text(tree) == "\"$b64:/g\" = \"v\"\n"
                                  "\"$b64:YQE\" = \"w\"\n"
                                  "\n"
                                  "[t.\"$b64:/Q\"]\n"
                                  "k = \"x\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_of_more_than_76_base64_characters_is_a_wrapped_literal_string,
                              Tree, documents) {
    auto const bytes57 = std::string(57, '\x01');
    auto const short_binary = bq::make_tree<Tree>({{"b", std::string_view(bytes57)}});
    BOOST_TEST(toml_text(short_binary) ==
               "b = { \"$b64\" = \"" + repeat_text("AQEB", 19) + "\" }\n");
    BOOST_TEST(round_trips(short_binary));

    auto const bytes115 = std::string(115, '\x01');
    auto const long_binary = bq::make_tree<Tree>({{"b", std::string_view(bytes115)}});
    BOOST_TEST(toml_text(long_binary) == "b = { \"$b64\" = '''\n" + repeat_text("AQEB", 19) + "\n" +
                                             repeat_text("AQEB", 19) + "\nAQ''' }\n");
    BOOST_TEST(round_trips(long_binary));

    auto const bytes114 = std::string(114, '\x01');
    auto const exact_lines = bq::make_tree<Tree>({{"b", std::string_view(bytes114)}});
    BOOST_TEST(toml_text(exact_lines) == "b = { \"$b64\" = '''\n" + repeat_text("AQEB", 19) + "\n" +
                                             repeat_text("AQEB", 19) + "''' }\n");
    BOOST_TEST(round_trips(exact_lines));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(trailing_tables_are_sections_and_earlier_ones_inline, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"a", {{"x", "1"}}},
        {"b", "2"},
        {"c", {{"y", "3"}, {"sub", {{"k", "v"}}}, {"s", "x"}}},
        {"d", {{"z", {{"w", "4"}}}}},
    });
    BOOST_TEST(toml_text(tree) == "a = { x = \"1\" }\n"
                                  "b = \"2\"\n"
                                  "\n"
                                  "[c]\n"
                                  "y = \"3\"\n"
                                  "sub = { k = \"v\" }\n"
                                  "s = \"x\"\n"
                                  "\n"
                                  "[d.z]\n"
                                  "w = \"4\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_table_with_only_sections_writes_no_header, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"tool", {{"ruff", {{"line-length", "88"}}}, {"black", {{"$b", {{"x", "y"}}}}}}},
    });
    BOOST_TEST(toml_text(tree) == "[tool.ruff]\n"
                                  "line-length = \"88\"\n"
                                  "\n"
                                  "[tool.black.\"$$b\"]\n"
                                  "x = \"y\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(trailing_arrays_of_tables_are_double_bracket_sections, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {"name", "x"},
        {"early", {{bq::append(""sv), {{"k", "v"}}}}},
        {"after", "1"},
        {"bin",
         {{bq::append(""sv), {{"name", "a"}, {"sub", {{"k", "v"}}}}},
          {bq::append(""sv), {{"deps", {{bq::append(""sv), {{"d", "1"}}}}}}}}},
        {"tool", {{"ruff", {{"line", "88"}}}}},
    });
    BOOST_TEST(toml_text(tree) == "name = \"x\"\n"
                                  "early = [\n"
                                  "  { k = \"v\" },\n"
                                  "]\n"
                                  "after = \"1\"\n"
                                  "\n"
                                  "[[bin]]\n"
                                  "name = \"a\"\n"
                                  "\n"
                                  "[bin.sub]\n"
                                  "k = \"v\"\n"
                                  "\n"
                                  "[[bin]]\n"
                                  "\n"
                                  "[[bin.deps]]\n"
                                  "d = \"1\"\n"
                                  "\n"
                                  "[tool.ruff]\n"
                                  "line = \"88\"\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_sequence_root_of_tables_is_an_items_array_of_tables, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({
        {bq::append(""sv), {{"k", "1"}}},
        {bq::append(""sv), {{"k", "2"}}},
    });
    BOOST_TEST(toml_text(tree) == "[[\"$items\"]]\n"
                                  "k = \"1\"\n"
                                  "\n"
                                  "[[\"$items\"]]\n"
                                  "k = \"2\"\n");
    BOOST_TEST(round_trips(tree));

    auto const keyed = bq::make_tree<Tree>({
        {"k",
         {{bq::self, "p"}, {bq::append("x"sv), {{"a", "1"}}}, {bq::append("x"sv), {{"b", "2"}}}}},
    });
    BOOST_TEST(toml_text(keyed) == "[k]\n"
                                   "\"$\" = \"p\"\n"
                                   "\"$key\" = \"x\"\n"
                                   "\n"
                                   "[[k.\"$items\"]]\n"
                                   "a = \"1\"\n"
                                   "\n"
                                   "[[k.\"$items\"]]\n"
                                   "b = \"2\"\n");
    BOOST_TEST(round_trips(keyed));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_array_with_a_non_table_element_stays_inline, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({
        {"mixed", {{bq::append(""sv), {{"k", "v"}}}, {bq::append(""sv), "s"}}},
    });
    BOOST_TEST(toml_text(tree) == "mixed = [\n"
                                  "  { k = \"v\" },\n"
                                  "  \"s\",\n"
                                  "]\n");
    BOOST_TEST(round_trips(tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_only_documents_survive_a_round_trip, Tree, documents) {
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {bq::append("item"sv), "true"},
        {bq::append("item"sv), "null"},
        {bq::append(""sv), "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9"},
        {"empty"},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    })));
    auto const long_text = std::string(16384, 'a');
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"name", "barraquito"},
        {"$schema", "$$"},
        {"$", "dollar"},
        {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
        {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
        {"text", "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9 \xE2\x80\xA8 \xEF\xBB\xBF"},
        {"empty"},
        {"", "empty key"},
        {"lines", "one\ntwo\n"},
        {"long", std::string_view(long_text)},
        {"wrapped", std::string(300, 'w') + " " + std::string(100, 'x')},
        {std::string(1100, 'k'), "long key"},
        {"pairs", {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
        {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
    })));
    BOOST_TEST(round_trips(bq::make_tree<Tree>({{bq::self, "p"}})));
    BOOST_TEST(round_trips(Tree()));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(binary_payloads_and_keys_survive_a_round_trip, Tree, documents) {
    auto const longest_text = std::string(16384, 'a');
    auto const long_text = longest_text + 'a';
    BOOST_TEST(round_trips(bq::make_tree<Tree>({
        {"leaf", "\x00\x01\xFF"sv},
        {"longest", std::string_view(longest_text)},
        {"long", std::string_view(long_text)},
        {"controls", "a\x01\x7F"},
        {"del", "\x7F"},
        {"c1", "a\xC2\x85"},
        {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
        {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
        {std::string_view(long_text), "v"},
        {bq::append("\x01"sv)},
        {bq::append("\x01"sv), {{bq::self, "p"}, {"$env", "e"}}},
        {"$env", {{"$key", "k"}, {"$tree", "t"}}},
        {"$b64:AQ", "named like a binary key"},
        {"same", {{bq::append("\xFE"sv), "1"}, {bq::append("\xFE"sv), {{bq::self, "\xFF"}}}}},
        {"$b64", "/w"},
        {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
    })));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(toml_1_1_input_is_written_as_toml_1_0, Tree, documents) {
    auto const result =
        bq::toml::read<Tree>("e = \"\\x41\\xE9\"\nt = 07:32\na = [{\n  x = \"1\",\n}, \"s\"]\n"sv);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(toml_text(*result) == "e = \"A\xC3\xA9\"\nt = \"07:32\"\na = [\n"
                                     "  { x = \"1\" },\n"
                                     "  \"s\",\n"
                                     "]\n");
}

BOOST_AUTO_TEST_CASE(any_tree_with_string_keys_and_byte_payloads_can_be_read_and_written) {
    using tree = bq::assoc_tree<
        std::string,
        bq::flexarray<std::byte, bq::test::sensor_blob, bq::test::misaligned_allocator<std::byte>>,
        std::hash<std::string>, std::equal_to<std::string>, std::allocator<void>, std::vector>;
    auto const text = "\"$\" = \"p\"\na = [\"1\"]\n\"$$b\" = \"\"\n\n[t]\nk = \"v\"\n"sv;
    auto const result = bq::toml::read<tree>(text);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->children().size() == 3u);
    BOOST_TEST(toml_text(*result) == text);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_sink_reports_the_bytes_written, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "b"}});
    std::string text(4, '.');
    BOOST_TEST((bq::toml::write(tree, text) ==
                std::unexpected(bq::toml::write_error{{bq::toml::write_errc::sink_full, 4}})));
    BOOST_TEST(text == "a = ");

    std::array<char, 8> buffer{};
    auto const written = bq::toml::write(tree, buffer, bq::format::native);
    BOOST_TEST_REQUIRE(written.has_value());
    BOOST_TEST(std::string_view(buffer.begin(), *written) == "a = \"b\"\n");
}

BOOST_AUTO_TEST_SUITE_END()
