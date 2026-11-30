#include <bq/doc.hpp>
#include <bq/format/csv.hpp>
#include <bq/make_tree.hpp>

#include "csv_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <iterator>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::format::csv::write_errc;
using bq::test::documents;
using bq::test::csv::byte_order_marks;
using bq::test::csv::keyed_rows;
using bq::test::csv::round_trips;
using bq::test::csv::round_trips_with_every_style;
using bq::test::csv::rows_of;
using bq::test::csv::write_text;

constexpr bq::format::csv::write_options cells{.header = false};
constexpr bq::format::csv::write_options keyed{};

template <class Tree>
std::string csv_text(Tree const& tree, bq::format::csv::write_options options) {
    auto const text = write_text(tree, options);
    BOOST_TEST_REQUIRE(text.has_value());
    return *text;
}

template <class Tree>
bool fails_with(Tree const& tree, void const* failed_tree, bq::format::csv::write_options options) {
    auto const result = write_text(tree, options);
    if (result.has_value()) {
        BOOST_TEST_MESSAGE("writes\n" << *result);
        return false;
    }
    BOOST_TEST_MESSAGE("error " << result.error().code.message());
    return result.error().code == write_errc::invalid_value && result.error().tree == failed_tree;
}

template <class Tree>
Tree const& first_child(Tree const& tree) {
    return tree.children().begin()->second;
}

} // namespace

BOOST_AUTO_TEST_SUITE(csv_write)

// Spec: Writing, records.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_table_writes_one_record_per_row, Tree, documents) {
    auto const tree = rows_of<Tree>({{"a", "b"}, {"1", "2", "3"}});
    BOOST_TEST(csv_text(tree, cells) == "a,b\r\n1,2,3\r\n");
    BOOST_TEST(csv_text(tree, {.header = false, .line_ending = bq::format::csv::line_ending::lf}) ==
               "a,b\n1,2,3\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_root_writes_nothing, Tree, documents) {
    BOOST_TEST(csv_text(Tree(), cells) == "");
}

// Spec: Writing, shape.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_payload_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "p"}});
    BOOST_TEST(fails_with(tree, &tree, cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_row_key_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{bq::append(""sv), "1"}}}});
    BOOST_TEST(fails_with(tree, &first_child(tree), cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_row_payload_is_an_invalid_value, Tree, documents) {
    auto const tree =
        bq::make_tree<Tree>({{bq::append(""sv), {{bq::self, "p"}, {bq::append(""sv), "1"}}}});
    BOOST_TEST(fails_with(tree, &first_child(tree), cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_row_without_cells_is_an_invalid_value, Tree, documents) {
    auto const tree = rows_of<Tree>({{"1"}, {}});
    BOOST_TEST(fails_with(tree, &std::next(tree.children().begin())->second, cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_cell_with_children_is_an_invalid_value, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append(""sv), {{bq::append(""sv), {{"x", "1"}}}}}});
    BOOST_TEST(fails_with(tree, &first_child(first_child(tree)), cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_cell_key_is_an_invalid_value_without_a_header, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::append(""sv), {{"k", "1"}}}});
    BOOST_TEST(fails_with(tree, &first_child(first_child(tree)), cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_that_are_not_utf8_are_written_unchanged, Tree, documents) {
    BOOST_TEST(csv_text(rows_of<Tree>({{"caf\xE9", "\xC3\x28"}}), cells) == "caf\xE9,\xC3\x28\r\n");
}

// Spec: Writing, quoting.
BOOST_AUTO_TEST_CASE_TEMPLATE(minimal_quotes_separators_quotes_and_line_ends, Tree, documents) {
    BOOST_TEST(csv_text(rows_of<Tree>({{"a,b", "c\"d", "e\rf", "g\nh", "plain"}}), cells) ==
               "\"a,b\",\"c\"\"d\",\"e\rf\",\"g\nh\",plain\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(minimal_quotes_only_an_empty_field_that_is_alone, Tree, documents) {
    BOOST_TEST(csv_text(rows_of<Tree>({{""}, {"a"}, {"", ""}}), cells) == "\"\"\r\na\r\n,\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(minimal_quotes_a_bom_prefix_in_the_first_field_only, Tree,
                              documents) {
    for (auto const bom : byte_order_marks) {
        std::string const field = std::string(bom) + "x";
        auto const tree = rows_of<Tree>({{field, field}, {field}});
        BOOST_TEST(csv_text(tree, cells) == "\"" + field + "\"," + field + "\r\n" + field + "\r\n");
        BOOST_TEST(round_trips(tree, cells));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(all_quotes_every_field, Tree, documents) {
    BOOST_TEST(csv_text(rows_of<Tree>({{"a", "", "b\"c"}}),
                        {.header = false, .quoting = bq::format::csv::quoting::all}) ==
               "\"a\",\"\",\"b\"\"c\"\r\n");
}

// Spec: Writing, records (separator).
BOOST_AUTO_TEST_CASE_TEMPLATE(another_separator_makes_the_comma_plain, Tree, documents) {
    auto const tree = rows_of<Tree>({{"a,b", "c;d", "e\tf"}});
    BOOST_TEST(csv_text(tree, {.header = false, .separator = ';'}) == "a,b;\"c;d\";e\tf\r\n");
    BOOST_TEST(csv_text(tree, {.header = false, .separator = '\t'}) == "a,b\tc;d\t\"e\tf\"\r\n");
}

// Spec: Writing, round trip.
BOOST_AUTO_TEST_CASE_TEMPLATE(every_accepted_document_reads_back_equal, Tree, documents) {
    auto const tables = {
        rows_of<Tree>({}),
        rows_of<Tree>({{"a", "b"}, {"1"}, {"x", "y", "z"}}),
        rows_of<Tree>({{""}, {"", ""}, {" "}, {"a\"b"}, {"\"a\""}}),
        rows_of<Tree>({{"a,b", "c\r\nd", "e\rf", "g\n"}, {"\n"}, {"\r"}}),
        rows_of<Tree>({{"caf\xE9", "\xC3\x28", "\0"sv}}),
        rows_of<Tree>({{"\xEF\xBB\xBF"}, {"\xEF\xBB\xBF"}}),
    };
    for (auto const& table : tables) {
        BOOST_TEST(round_trips_with_every_style(table, cells));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(canonical_text_round_trips_byte_exact, Tree, documents) {
    auto const text =
        "a,b,c\r\n\"\"\r\n,\r\n\"x,y\",\"say \"\"hi\"\"\",\"1\r\n2\"\r\n caf\xE9 \r\n"sv;
    auto const tree = bq::csv.read<Tree>(text, {.header = false});
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(csv_text(*tree, cells) == text);
}

// Spec: Public API, sinks.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_full_fixed_buffer_reports_the_bytes_written, Tree, documents) {
    std::array<char, 5> out{};
    auto const result = bq::csv.write(rows_of<Tree>({{"abc", "def"}}), out, cells);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == write_errc::sink_full));
    BOOST_TEST(result.error().offset == 5u);
    BOOST_TEST(result.error().tree == nullptr);
    BOOST_TEST(std::string_view(out.data(), out.size()) == "abc,d");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_large_enough_fixed_buffer_returns_the_end, Tree, documents) {
    std::array<char, 8> out{};
    auto const result = bq::csv.write(rows_of<Tree>({{"a", "b"}}), out, cells);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == out.begin() + 5));
    BOOST_TEST(std::string_view(out.data(), 5) == "a,b\r\n");
}

BOOST_AUTO_TEST_CASE(a_back_inserter_sink_appends) {
    std::string text = "> ";
    auto const result = bq::csv.write(
        rows_of<bq::doc>({{"a", "b"}}),
        std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), cells);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(text == "> a,b\r\n");
}

// Spec: Writing, records with a header.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_keyed_table_writes_the_header_then_one_record_per_row, Tree,
                              documents) {
    auto const tree = keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}, {{"a", "3"}, {"b", "4"}}});
    BOOST_TEST(csv_text(tree, keyed) == "a,b\r\n1,2\r\n3,4\r\n");
    BOOST_TEST(csv_text(tree, {.line_ending = bq::format::csv::line_ending::lf}) ==
               "a,b\n1,2\n3,4\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_root_writes_nothing_with_a_header, Tree, documents) {
    BOOST_TEST(csv_text(Tree(), keyed) == "");
}

// Spec: Writing, shape.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_shape_rules_also_apply_with_a_header, Tree, documents) {
    auto const root_payload = bq::make_tree<Tree>({{bq::self, "p"}});
    BOOST_TEST(fails_with(root_payload, &root_payload, keyed));
    auto const row_key = bq::make_tree<Tree>({{"r", {{"a", "1"}}}});
    BOOST_TEST(fails_with(row_key, &first_child(row_key), keyed));
    auto const row_payload =
        bq::make_tree<Tree>({{bq::append(""sv), {{bq::self, "p"}, {"a", "1"}}}});
    BOOST_TEST(fails_with(row_payload, &first_child(row_payload), keyed));
    auto const no_cells = keyed_rows<Tree>({{{"a", "1"}}, {}});
    BOOST_TEST(fails_with(no_cells, &std::next(no_cells.children().begin())->second, keyed));
    auto const cell_children = bq::make_tree<Tree>({{bq::append(""sv), {{"a", {{"x", "1"}}}}}});
    BOOST_TEST(fails_with(cell_children, &first_child(first_child(cell_children)), keyed));
}

// Spec: Writing, header and placement.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_header_is_the_union_of_the_keys_in_first_seen_order, Tree,
                              documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"b", "1"}}, {{"a", "2"}, {"c", "3"}}, {{"b", "4"}}}),
                        {}) == "b,a,c\r\n1\r\n,2,3\r\n4\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_repeated_in_one_row_gives_one_column_per_repeat, Tree,
                              documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}, {"a", "3"}}, {{"a", "4"}}}),
                        {}) == "a,b,a\r\n1,2,3\r\n4\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", "1"}}, {{"a", "2"}, {"a", "3"}}}), keyed) ==
               "a,a\r\n1\r\n2,3\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(cells_are_placed_by_key_and_gaps_are_empty_fields, Tree, documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}, {"c", "3"}},
                                          {{"c", "4"}, {"a", "5"}},
                                          {{"b", "6"}},
                                          {{"c", ""}}}),
                        {}) == "a,b,c\r\n1,2,3\r\n5,,4\r\n,6\r\n,,\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_keys_are_header_names, Tree, documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", "1"}, {"", "2"}, {"", "3"}}}), keyed) ==
               "a,,\r\n1,2,3\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"", "1"}}}), keyed) == "\"\"\r\n1\r\n");
}

// Spec: Writing, quoting.
BOOST_AUTO_TEST_CASE_TEMPLATE(header_fields_follow_the_quoting_rules, Tree, documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a,b", "1"}, {"c\"d", "2"}, {"e\nf", "3"}}}), keyed) ==
               "\"a,b\",\"c\"\"d\",\"e\nf\"\r\n1,2,3\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", ""}}}), keyed) == "a\r\n\"\"\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"", ""}}}), keyed) == "\"\"\r\n\"\"\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a", ""}, {"b", "2"}}}),
                        {.quoting = bq::format::csv::quoting::all}) ==
               "\"a\",\"b\"\r\n\"\",\"2\"\r\n");
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"a,b", "1"}, {"c;d", "2"}}}), {.separator = ';'}) ==
               "a,b;\"c;d\"\r\n1;2\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bom_prefix_is_quoted_in_the_first_header_name_only, Tree,
                              documents) {
    for (auto const bom : byte_order_marks) {
        std::string const name = std::string(bom) + "x";
        auto const tree = keyed_rows<Tree>({{{name, name}, {"y", name}}});
        BOOST_TEST(csv_text(tree, keyed) == "\"" + name + "\",y\r\n" + name + "," + name + "\r\n");
        BOOST_TEST(round_trips(tree, keyed));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(header_names_that_are_not_utf8_are_written_unchanged, Tree,
                              documents) {
    BOOST_TEST(csv_text(keyed_rows<Tree>({{{"caf\xE9", "1"}, {"\xC3\x28", "2"}}}), keyed) ==
               "caf\xE9,\xC3\x28\r\n1,2\r\n");
}

// Spec: Writing, round trip.
BOOST_AUTO_TEST_CASE_TEMPLATE(every_accepted_keyed_document_reads_back_equal, Tree, documents) {
    auto const tables = {
        keyed_rows<Tree>({}),
        keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}, {"c", "3"}}, {{"a", "4"}}, {{"a", ""}}}),
        keyed_rows<Tree>({{{"a", "1"}, {"a", "2"}, {"b", "3"}}, {{"a", "4"}, {"a", "5"}}}),
        keyed_rows<Tree>({{{"", ""}}, {{"", " "}}}),
        keyed_rows<Tree>({{{"a", "1"}, {"", "2"}, {"", "3"}}}),
        keyed_rows<Tree>({{{"a,b", "c\r\nd"}, {"e\"f", "g\n"}, {"\r", "\"h\""}}}),
        keyed_rows<Tree>({{{"caf\xE9", "\xC3\x28"}, {"\0"sv, "\0"sv}}}),
        keyed_rows<Tree>({{{"\xEF\xBB\xBF", "\xEF\xBB\xBF"}}}),
    };
    for (auto const& table : tables) {
        BOOST_TEST(round_trips_with_every_style(table, keyed));
    }
}

// Spec: Writing, losses.
BOOST_AUTO_TEST_CASE_TEMPLATE(cells_read_back_in_header_column_order, Tree, documents) {
    auto const text =
        csv_text(keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}, {{"b", "3"}, {"a", "4"}}}), keyed);
    BOOST_TEST(text == "a,b\r\n1,2\r\n4,3\r\n");
    BOOST_TEST((bq::csv.read<Tree>(text).value() ==
                keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}, {{"a", "4"}, {"b", "3"}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_gap_reads_back_as_an_empty_cell, Tree, documents) {
    auto const text = csv_text(keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}, {{"b", "3"}}}), keyed);
    BOOST_TEST(text == "a,b\r\n1,2\r\n,3\r\n");
    BOOST_TEST((bq::csv.read<Tree>(text).value() ==
                keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}, {{"a", ""}, {"b", "3"}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(extra_cells_pad_the_header_with_empty_names, Tree, documents) {
    auto const tree = bq::csv.read<Tree>("a\n1,2\n");
    BOOST_TEST_REQUIRE(tree.has_value());
    auto const text = csv_text(*tree, keyed);
    BOOST_TEST(text == "a,\r\n1,2\r\n");
    BOOST_TEST((bq::csv.read<Tree>(text).value() == *tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_column_that_no_row_reaches_is_not_written, Tree, documents) {
    auto const tree = bq::csv.read<Tree>("a,b\n1\n2\n");
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(csv_text(*tree, keyed) == "a\r\n1\r\n2\r\n");
    auto const header_only = bq::csv.read<Tree>("a,b\n");
    BOOST_TEST_REQUIRE(header_only.has_value());
    BOOST_TEST(csv_text(*header_only, keyed) == "");
}

// Spec: Writing, round trip.
BOOST_AUTO_TEST_CASE_TEMPLATE(canonical_keyed_text_round_trips_byte_exact, Tree, documents) {
    for (auto const text :
         {"a,b,\"c,d\"\r\n1,2,3\r\n,x\r\n4\r\n\"\"\r\n\"say \"\"hi\"\"\",\"1\r\n2\",caf\xE9\r\n"sv,
          "\"\"\r\n\"\"\r\nx\r\n"sv}) {
        auto const tree = bq::csv.read<Tree>(text);
        BOOST_TEST_REQUIRE(tree.has_value());
        BOOST_TEST(csv_text(*tree, keyed) == text);
    }
    auto const lf_all = "\"a\",\"b\"\n\"1\",\"\"\n"sv;
    auto const tree = bq::csv.read<Tree>(lf_all);
    BOOST_TEST_REQUIRE(tree.has_value());
    BOOST_TEST(csv_text(*tree, {.line_ending = bq::format::csv::line_ending::lf,
                                .quoting = bq::format::csv::quoting::all}) == lf_all);
}

BOOST_AUTO_TEST_SUITE_END()
