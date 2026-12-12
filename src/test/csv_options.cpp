#include <bq/doc.hpp>
#include <bq/format.hpp>
#include <bq/format/csv.hpp>
#include <bq/make_tree.hpp>

#include "csv_support.hpp"
#include "format_support.hpp"
#include "mux_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <iterator>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>

namespace {

namespace csv = bq::format::csv;
namespace fid = bq::format::id;

using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::csv::keyed_rows;
using bq::test::csv::rows_of;
using bq::test::csv::write_text;

constexpr auto utf8_bom = "\xEF\xBB\xBF"sv;

template <class Tree>
std::string csv_text(Tree const& tree, csv::write_options const& options) {
    auto const text = write_text(tree, options);
    BOOST_TEST_REQUIRE(text.has_value());
    return *text;
}

template <class Tree>
void reads_back(std::string const& text, Tree const& tree, csv::write_options const& options) {
    auto const back = bq::csv.read<Tree>(
        text, {.header = options.header, .separator = options.separator, .quote = options.quote});
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << text);
}

struct character_pair {
    char separator;
    char quote;
};

constexpr std::array<character_pair, 7> invalid_pairs{
    {{',', ','}, {'\'', '\''}, {'"', '"'}, {',', '\r'}, {',', '\n'}, {'\r', '"'}, {'\n', '"'}}};

std::string printable(char c) {
    return c == '\r' ? "CR" : c == '\n' ? "LF" : std::string(1, c);
}

bq::doc settings_of(character_pair const& pair) {
    return bq::make_doc({{"csv",
                          {{"separator", std::string_view(&pair.separator, 1)},
                           {"quote", std::string_view(&pair.quote, 1)}}}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(csv_options)

BOOST_AUTO_TEST_CASE_TEMPLATE(bom_writes_a_utf8_bom_before_the_first_record, Tree, documents) {
    auto const tree = rows_of<Tree>({{"a", "b"}, {"1", "2"}});
    csv::write_options const options{.header = false, .bom = true};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == std::string(utf8_bom) + "a,b\r\n1,2\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bom_writes_a_utf8_bom_before_the_header, Tree, documents) {
    auto const tree = keyed_rows<Tree>({{{"x", "1"}, {"y", "2"}}});
    csv::write_options const options{.bom = true};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == std::string(utf8_bom) + "x,y\r\n1,2\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bom_is_written_also_for_an_empty_root, Tree, documents) {
    csv::write_options const options{.header = false, .bom = true};
    auto const text = csv_text(Tree(), options);
    BOOST_TEST(text == utf8_bom);
    reads_back(text, Tree(), options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(bom_keeps_the_guard_on_a_first_cell_that_starts_with_a_bom, Tree,
                              documents) {
    std::string const field = std::string(utf8_bom) + "x";
    auto const tree = rows_of<Tree>({{field, field}});
    csv::write_options const options{.header = false, .bom = true};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == std::string(utf8_bom) + "\"" + field + "\"," + field + "\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_apostrophe_quote_reads_quoted_fields_and_double_quotes_as_data,
                              Tree, documents) {
    auto const text = "'a,b','c''d',\"e\"\n'x\ny',z\n"sv;
    auto const read = bq::csv.read<Tree>(text, {.header = false, .quote = '\''});
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST((*read == rows_of<Tree>({{"a,b", "c'd", "\"e\""}, {"x\ny", "z"}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_apostrophe_quote_writes_quoted_fields_and_plain_double_quotes,
                              Tree, documents) {
    auto const tree = rows_of<Tree>({{"a,b", "c'd", "\"e\""}, {"x\ny", ""}});
    csv::write_options const options{.header = false, .quote = '\''};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == "'a,b','c''d',\"e\"\r\n'x\ny',\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_apostrophe_quote_with_all_quoting_and_a_header_round_trips, Tree,
                              documents) {
    auto const tree = keyed_rows<Tree>({{{"k'1", "v"}, {"k2", "\"w\""}}});
    csv::write_options const options{.quote = '\'', .quoting = csv::quoting::all};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == "'k''1','k2'\r\n'v','\"w\"'\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_double_quote_separator_is_valid_with_another_quote, Tree,
                              documents) {
    auto const tree = rows_of<Tree>({{"a\"b", "c"}});
    csv::write_options const options{.header = false, .separator = '"', .quote = '\''};
    auto const text = csv_text(tree, options);
    BOOST_TEST(text == "'a\"b'\"c\r\n");
    reads_back(text, tree, options);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_invalid_separator_and_quote_pair_fails_the_read, Tree, documents) {
    for (auto const& [separator, quote] : invalid_pairs) {
        BOOST_TEST_CONTEXT("separator " << printable(separator) << ", quote " << printable(quote)) {
            auto const result = bq::csv.read<Tree>(
                "a,b\n"sv, {.header = false, .separator = separator, .quote = quote});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST(
                (result.error() == csv::read_error{{csv::read_errc::invalid_option, 0}, 0, 0}));
            BOOST_TEST((result.error().code == bq::format::errc::invalid_value));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_invalid_separator_and_quote_pair_fails_the_write_before_any_byte,
                              Tree, documents) {
    auto const tree = rows_of<Tree>({{"a"}});
    for (auto const& [separator, quote] : invalid_pairs) {
        BOOST_TEST_CONTEXT("separator " << printable(separator) << ", quote " << printable(quote)) {
            std::string text;
            auto const result = bq::csv.write(
                tree, std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel),
                {.header = false, .separator = separator, .quote = quote, .bom = true});
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error().code == csv::write_errc::invalid_option));
            BOOST_TEST((result.error().code == bq::format::errc::invalid_value));
            BOOST_TEST(result.error().offset == 0u);
            BOOST_TEST(result.error().tree == nullptr);
            BOOST_TEST(text.empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(mux_settings_set_bom_and_quote) {
    auto const settings = bq::make_doc({{"csv", {{"bom", "true"}, {"quote", "'"}}}});
    auto const document = bq::make_doc({{bq::append(""sv), {{"a", "x,'y'"}, {"b", "\""}}}});

    std::string const text = bq::mux.write(document, fid::csv, {}, settings);

    BOOST_TEST(text == std::string(utf8_bom) + "a,b\r\n'x,''y''',\"\r\n");
    BOOST_TEST((bq::mux.read(text, fid::csv, {}, settings) == document));
}

BOOST_AUTO_TEST_CASE(an_invalid_pair_from_mux_settings_fails_with_invalid_option) {
    for (auto const& pair : invalid_pairs) {
        BOOST_TEST_CONTEXT("separator " << printable(pair.separator) << ", quote "
                                        << printable(pair.quote)) {
            auto const settings = settings_of(pair);
            std::ostringstream out;
            auto const write_failure = bq::test::mux_failure(
                [&] { bq::mux.write(bq::test::row_document(), out, fid::csv, {}, settings); });
            auto const read_failure = bq::test::mux_failure(
                [&] { bq::mux.read(std::string_view("a,b\n"), fid::csv, {}, settings); });

            BOOST_TEST_REQUIRE(write_failure.has_value());
            BOOST_TEST((write_failure->code == csv::write_errc::invalid_option));
            BOOST_TEST(write_failure->offset == 0u);
            BOOST_TEST(out.str().empty());
            BOOST_TEST_REQUIRE(read_failure.has_value());
            BOOST_TEST((read_failure->code == csv::read_errc::invalid_option));
            BOOST_TEST(read_failure->offset == 0u);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
