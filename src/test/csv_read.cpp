#include <bq/doc.hpp>
#include <bq/format/csv.hpp>
#include <bq/format/profile.hpp>
#include <bq/make_tree.hpp>

#include "csv_support.hpp"
#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <initializer_list>
#include <memory_resource>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::format::csv::read_errc;
using bq::test::documents;
using bq::test::csv::fails_at;
using bq::test::csv::keyed_rows;
using bq::test::csv::reads_as;
using bq::test::csv::rows_of;

constexpr bq::format::csv::read_options cells{.header = false};

template <class Tree>
bool reads_as_cells(std::string_view text, std::initializer_list<bq::test::csv::row_cells> rows) {
    return reads_as(text, rows_of<Tree>(rows), cells);
}

template <class Tree>
bool reads_as_cells_with(char separator, std::string_view text,
                         std::initializer_list<bq::test::csv::row_cells> rows) {
    return reads_as(text, rows_of<Tree>(rows), {.header = false, .separator = separator});
}

template <class Tree>
bool reads_as_keyed(std::string_view text, std::initializer_list<bq::test::csv::keyed_cells> rows) {
    return reads_as(text, keyed_rows<Tree>(rows), {});
}

// One Profile (Interop): it may be named; the Native Profile does not compile.
template <class Profile>
concept reads_and_writes_with =
    requires(bq::doc const& tree, std::span<char> out, Profile profile) {
        bq::csv.read(std::string_view(), profile);
        bq::csv.write(tree, out, profile);
    };

static_assert(reads_and_writes_with<bq::profile::interop_t>);
static_assert(!reads_and_writes_with<bq::profile::native_t>);

} // namespace

BOOST_AUTO_TEST_SUITE(csv_read)

// Spec: Public API.
BOOST_AUTO_TEST_CASE(the_interop_profile_can_be_named) {
    BOOST_TEST((bq::csv.read("a,b\n1,2", bq::profile::interop, cells).value() ==
                rows_of<bq::doc>({{"a", "b"}, {"1", "2"}})));
}

BOOST_AUTO_TEST_CASE(a_string_literal_reads) {
    BOOST_TEST(
        (bq::csv.read("a,b\n1,2", cells).value() == rows_of<bq::doc>({{"a", "b"}, {"1", "2"}})));
}

BOOST_AUTO_TEST_CASE(a_character_array_without_a_trailing_nul_loses_nothing) {
    char const text[] = {'a', ',', 'b'};
    BOOST_TEST((bq::csv.read(text, cells).value() == rows_of<bq::doc>({{"a", "b"}})));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text = "a payload too long for the inline buffer of the tree,b\n"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    std::optional<bq::test::pmr_doc> result;
    result = bq::csv.read<bq::test::pmr_doc>(text, cells, allocator).value();
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [key, row] = *result->children().begin();
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(row.get_allocator().resource() == &arena);
    BOOST_TEST(row.children().begin()->second.get_allocator().resource() == &arena);
    BOOST_TEST((*result == rows_of<bq::test::pmr_doc>(
                               {{"a payload too long for the inline buffer of the tree", "b"}})));
}

BOOST_AUTO_TEST_CASE(the_allocator_only_overload_reads_with_default_options) {
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    auto const result = bq::csv.read<bq::test::pmr_doc>("", allocator);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    BOOST_TEST(result->children().empty());
}

// Spec: Document mapping, max_entries.
BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_counts_the_root_rows_and_cells, Tree, documents) {
    auto const text = "a,b\r\n1,\"c\"\n"sv;
    BOOST_TEST(reads_as(text, rows_of<Tree>({{"a", "b"}, {"1", "c"}}),
                        {.header = false, .max_entries = 7}));
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 7, 2, 3, {.header = false, .max_entries = 6}));
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 5, 2, 1, {.header = false, .max_entries = 4}));
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 0, 1, 1, {.header = false, .max_entries = 1}));
}

// Spec: Input encodings.
BOOST_AUTO_TEST_CASE_TEMPLATE(utf8_with_and_without_a_bom_read_the_same, Tree, documents) {
    auto const expected = rows_of<Tree>({{"a", "b"}, {"1", "2"}});
    BOOST_TEST(reads_as("a,b\n1,2\n", expected, cells));
    BOOST_TEST(reads_as("\xEF\xBB\xBF"
                        "a,b\n1,2\n",
                        expected, cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_second_utf8_bom_is_kept_in_the_first_field, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("\xEF\xBB\xBF\xEF\xBB\xBF"
                                    "a,b",
                                    {{"\xEF\xBB\xBF"
                                      "a",
                                      "b"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_bom_without_records_reads_as_an_empty_root, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("\xEF\xBB\xBF", {}));
    BOOST_TEST(reads_as_cells<Tree>("\xEF\xBB\xBF\r\n\n", {}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_wide_bom_is_an_unsupported_encoding, Tree, documents) {
    for (auto const text :
         {"\xFE\xFF\0a"sv, "\xFF\xFE\x61\0"sv, "\xFF\xFE\0\0a\0\0\0"sv, "\0\0\xFE\xFF\0\0\0a"sv}) {
        BOOST_TEST(fails_at<Tree>(text, read_errc::unsupported_encoding, 0, 1, 1, cells));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_wide_bom_is_an_unsupported_encoding_also_with_a_header, Tree,
                              documents) {
    for (auto const text :
         {"\xFE\xFF\0a"sv, "\xFF\xFE\x61\0"sv, "\xFF\xFE\0\0a\0\0\0"sv, "\0\0\xFE\xFF\0\0\0a"sv}) {
        BOOST_TEST(fails_at<Tree>(text, read_errc::unsupported_encoding, 0, 1, 1, {}));
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_skipped_utf8_bom_still_counts_in_the_error_offset, Tree,
                              documents) {
    auto const text = "\xEF\xBB\xBF"
                      "a,b\n"sv;
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 3, 1, 4, {.header = false, .max_entries = 1}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_that_are_not_utf8_pass_through, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("caf\xE9,\xC3\x28\n", {{"caf\xE9", "\xC3\x28"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_nul_byte_is_an_ordinary_byte, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a\0b,\"\0\"\n"sv, {{"a\0b"sv, "\0"sv}}));
}

// Spec: Records and fields.
BOOST_AUTO_TEST_CASE_TEMPLATE(lf_crlf_and_cr_files_read_the_same, Tree, documents) {
    auto const expected = rows_of<Tree>({{"a", "b"}, {"1", "2"}});
    BOOST_TEST(reads_as("a,b\n1,2\n", expected, cells));
    BOOST_TEST(reads_as("a,b\r\n1,2\r\n", expected, cells));
    BOOST_TEST(reads_as("a,b\r1,2\r", expected, cells));
    BOOST_TEST(reads_as("a,b\r\n1,2\r", expected, cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(lf_then_cr_is_two_line_ends, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a\n\rb\n\r", {{"a"}, {"b"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(blank_lines_are_skipped, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("\n\r\n\ra\n\n\r\nb\r\n\n\r", {{"a"}, {"b"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_line_of_quotes_spaces_or_separators_is_not_blank, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("\"\"\n  \n,\n", {{""}, {"  "}, {"", ""}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(empty_and_blank_only_inputs_read_as_an_empty_root, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("", {}));
    BOOST_TEST(reads_as_cells<Tree>("\r\n\n\r", {}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_last_record_needs_no_line_end, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a,b\nc", {{"a", "b"}, {"c"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b\nc\n", {{"a", "b"}, {"c"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,\"b\"", {{"a", "b"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_trailing_separator_gives_a_last_empty_field, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a,\nb,", {{"a", ""}, {"b", ""}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(spaces_are_field_bytes, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>(" a , b ", {{" a ", " b "}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_quote_inside_an_unquoted_field_is_a_literal_byte, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a\"b", {{"a\"b"}}));
    BOOST_TEST(reads_as_cells<Tree>(" \"a\"", {{" \"a\""}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_quoted_field_keeps_separators_line_ends_and_doubled_quotes, Tree,
                              documents) {
    BOOST_TEST(reads_as_cells<Tree>("\"a,b\",\"c\rd\",\"e\nf\",\"g\r\nh\",\"i\"\"j\"",
                                    {{"a,b", "c\rd", "e\nf", "g\r\nh", "i\"j"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bytes_after_the_closing_quote_continue_the_field, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("\"a\"b,c", {{"ab", "c"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"a\" ,b", {{"a ", "b"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"a\"b\"c\",d", {{"ab\"c\"", "d"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_unterminated_quoted_field_is_an_unexpected_end, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("a\r\nb,\"c\nd", read_errc::unexpected_end, 9, 3, 2, cells));
    BOOST_TEST(fails_at<Tree>("\"a\"\"", read_errc::unexpected_end, 4, 1, 5, cells));
    BOOST_TEST(fails_at<Tree>("x\r\"a\r\n", read_errc::unexpected_end, 6, 3, 1, cells));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(other_separators_make_the_comma_data, Tree, documents) {
    BOOST_TEST(reads_as_cells_with<Tree>(';', "a,b;\"c;d\"\n", {{"a,b", "c;d"}}));
    BOOST_TEST(reads_as_cells_with<Tree>('\t', "a,b\tc\n", {{"a,b", "c"}}));
    BOOST_TEST(reads_as_cells_with<Tree>('|', "a,b|c|\n", {{"a,b", "c", ""}}));
    BOOST_TEST(reads_as_cells_with<Tree>('\x1F',
                                         "a,b\x1F"
                                         "c\n",
                                         {{"a,b", "c"}}));
}

// Lib/test/test_csv.py (TestDialectExcel), PSF License.
BOOST_AUTO_TEST_CASE_TEMPLATE(cpython_excel_dialect_cases, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("abc", {{"abc"}}));
    BOOST_TEST(reads_as_cells<Tree>("1,2,3,4,5", {{"1", "2", "3", "4", "5"}}));
    BOOST_TEST(reads_as_cells<Tree>("", {}));
    BOOST_TEST(reads_as_cells<Tree>(",", {{"", ""}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\"", {{""}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\",", {{"", ""}}));
    BOOST_TEST(reads_as_cells<Tree>(",\"\"", {{"", ""}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\"\"\"", {{"\""}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\"\"\"\"\"", {{"\"\""}}));
    BOOST_TEST(reads_as_cells<Tree>("a\"\"b", {{"a\"\"b"}}));
    BOOST_TEST(reads_as_cells<Tree>("a\"b\"c", {{"a\"b\"c"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"a\"b", {{"ab"}}));
    BOOST_TEST(reads_as_cells<Tree>("a\"b", {{"a\"b"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"a\" \"b\"", {{"a \"b\""}}));
    BOOST_TEST(reads_as_cells<Tree>(" \"a\"", {{" \"a\""}}));
    BOOST_TEST(reads_as_cells<Tree>("1,2,3,\"I think, therefore I am\",5,6",
                                    {{"1", "2", "3", "I think, therefore I am", "5", "6"}}));
    BOOST_TEST(reads_as_cells<Tree>(
        "1,2,3,\"\"\"I see,\"\" said the blind man\",\"as he picked up his hammer and saw\"",
        {{"1", "2", "3", "\"I see,\" said the blind man", "as he picked up his hammer and saw"}}));
    BOOST_TEST(reads_as_cells<Tree>(
        "1,2,3,\"\"\"I see,\"\"\nsaid the blind man\",\"as he picked "
        "up his\nhammer and saw\"\n9,8,7,6",
        {{"1", "2", "3", "\"I see,\"\nsaid the blind man", "as he picked up his\nhammer and saw"},
         {"9", "8", "7", "6"}}));
    BOOST_TEST(reads_as_cells<Tree>("12,12,1\",", {{"12", "12", "1\"", ""}}));
}

// src/encoding/csv/reader_test.go, BSD-3-Clause. Go's LazyQuotes cases; a CRLF inside quotes
// stays CRLF here.
BOOST_AUTO_TEST_CASE_TEMPLATE(go_reader_cases, Tree, documents) {
    BOOST_TEST(reads_as_cells<Tree>("a,b,c\n", {{"a", "b", "c"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b\r\nc,d\r\n", {{"a", "b"}, {"c", "d"}}));
    BOOST_TEST(reads_as_cells<Tree>(
        "#field1,field2,field3\n\"aaa\",\"bb\nb\",\"ccc\"\n\"a,a\",\"b\"\"bb\",\"ccc\"\n"
        "zzz,yyy,xxx\n",
        {{"#field1", "field2", "field3"},
         {"aaa", "bb\nb", "ccc"},
         {"a,a", "b\"bb", "ccc"},
         {"zzz", "yyy", "xxx"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c", {{"a", "b", "c"}}));
    BOOST_TEST(reads_as_cells_with<Tree>(';', "a;b;c\n", {{"a", "b", "c"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"two\nline\",\"one line\",\"three\nline\nfield\"",
                                    {{"two\nline", "one line", "three\nline\nfield"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c\n\nd,e,f\n\n", {{"a", "b", "c"}, {"d", "e", "f"}}));
    BOOST_TEST(reads_as_cells<Tree>(" a,  b,   c\n", {{" a", "  b", "   c"}}));
    BOOST_TEST(reads_as_cells<Tree>("a \"word\",\"b\"", {{"a \"word\"", "b"}}));
    BOOST_TEST(reads_as_cells<Tree>("a\"\"b,c", {{"a\"\"b", "c"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c\nd,e", {{"a", "b", "c"}, {"d", "e"}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c,", {{"a", "b", "c", ""}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c,\n", {{"a", "b", "c", ""}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c, ", {{"a", "b", "c", " "}}));
    BOOST_TEST(reads_as_cells<Tree>("a,b,c\nd,e,f\ng,hi,",
                                    {{"a", "b", "c"}, {"d", "e", "f"}, {"g", "hi", ""}}));
    BOOST_TEST(reads_as_cells<Tree>("A,\"Hello\r\nHi\",B\r\n", {{"A", "Hello\r\nHi", "B"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\n\n\n\n\"", {{"\n\n\n\n"}}));
    BOOST_TEST(reads_as_cells<Tree>("\r\n\r\n\r\n\r\n", {}));
    BOOST_TEST(reads_as_cells<Tree>("\"foo\"\"bar\"\r\n", {{"foo\"bar"}}));
    BOOST_TEST(reads_as_cells<Tree>("\"\"\"\"\"\"\"\"", {{"\"\"\""}}));
    BOOST_TEST(reads_as_cells<Tree>("\"field\"\r\r", {{"field"}}));
}

// Spec: Document mapping, rows keyed by header.
BOOST_AUTO_TEST_CASE_TEMPLATE(one_file_reads_in_both_shapes, Tree, documents) {
    auto const text = "a,b\n1,2\n3,4\n"sv;
    BOOST_TEST(reads_as_keyed<Tree>(text, {{{"a", "1"}, {"b", "2"}}, {{"a", "3"}, {"b", "4"}}}));
    BOOST_TEST(reads_as_cells<Tree>(text, {{"a", "b"}, {"1", "2"}, {"3", "4"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_header_names_give_repeated_keys, Tree, documents) {
    BOOST_TEST(reads_as_keyed<Tree>("a,a,b\n1,2,3\n", {{{"a", "1"}, {"a", "2"}, {"b", "3"}}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_header_name_gives_the_empty_key, Tree, documents) {
    BOOST_TEST(reads_as_keyed<Tree>("a,,c\n1,2,3\n", {{{"a", "1"}, {"", "2"}, {"c", "3"}}}));
    BOOST_TEST(reads_as_keyed<Tree>("\"\"\n1\n", {{{"", "1"}}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_missing_trailing_cell_has_no_entry_but_an_empty_cell_has_one, Tree,
                              documents) {
    BOOST_TEST(reads_as_keyed<Tree>(
        "a,b,c\n1\n1,,\n1,2\n",
        {{{"a", "1"}}, {{"a", "1"}, {"b", ""}, {"c", ""}}, {{"a", "1"}, {"b", "2"}}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(extra_cells_get_the_empty_key_after_the_keyed_cells, Tree,
                              documents) {
    BOOST_TEST(reads_as_keyed<Tree>("a\n1,2,3\n", {{{"a", "1"}, {"", "2"}, {"", "3"}}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_header_only_file_reads_as_an_empty_root_and_loses_its_header, Tree,
                              documents) {
    BOOST_TEST(reads_as_keyed<Tree>("a,b\r\n", {}));
    BOOST_TEST(reads_as_keyed<Tree>("a,b", {}));
    BOOST_TEST(reads_as_cells<Tree>("a,b\r\n", {{"a", "b"}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(blank_lines_before_the_header_are_skipped, Tree, documents) {
    BOOST_TEST(reads_as_keyed<Tree>("\r\n\n\ra,b\n\n1,2\n", {{{"a", "1"}, {"b", "2"}}}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_first_header_name_has_no_bom, Tree, documents) {
    auto const expected = keyed_rows<Tree>({{{"a", "1"}, {"b", "2"}}});
    BOOST_TEST(reads_as("a,b\n1,2\n", expected, {}));
    BOOST_TEST(reads_as("\xEF\xBB\xBF"
                        "a,b\n1,2\n",
                        expected, {}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(header_names_keep_bytes_that_are_not_utf8, Tree, documents) {
    BOOST_TEST(reads_as_keyed<Tree>("caf\xE9,\xC3\x28,\"q\"\"\"\nx,y,z\n",
                                    {{{"caf\xE9", "x"}, {"\xC3\x28", "y"}, {"q\"", "z"}}}));
}

// Spec: Document mapping, max_entries.
BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_does_not_count_the_header, Tree, documents) {
    auto const text = "h,i\n\na,b\r\n1,\"c\"\n"sv;
    auto const expected = keyed_rows<Tree>({{{"h", "a"}, {"i", "b"}}, {{"h", "1"}, {"i", "c"}}});
    BOOST_TEST(reads_as(text, expected, {.max_entries = 7}));
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 12, 4, 3, {.max_entries = 6}));
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 10, 4, 1, {.max_entries = 4}));
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 5, 3, 1, {.max_entries = 1}));
    BOOST_TEST(reads_as("h,i\n"sv, keyed_rows<Tree>({}), {.max_entries = 1}));
}

BOOST_AUTO_TEST_SUITE_END()
