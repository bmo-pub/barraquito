#include <bq/doc.hpp>
#include <bq/format/csv.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/error.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace {

using namespace std::string_view_literals;

using condition = bq::format::errc;

using bq::test::matches_none;
using bq::test::matches_only;

} // namespace

static_assert(std::is_same_v<bq::format::csv::read_error, bq::format::text_read_error>);
static_assert(std::is_same_v<bq::format::csv::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(csv_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::csv::read_errc>().name()) ==
               "bq.csv.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::csv::write_errc>().name()) ==
               "bq.csv.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::format::csv::read_errc;
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unsupported_encoding, condition::unsupported));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_only(read_errc::invalid_option, condition::invalid_value));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::csv::read_errc>())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::csv::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_option, condition::invalid_value));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::csv::write_errc>())));
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result =
        bq::csv.read(std::string_view("a,b\r\nc,d\n"), {.header = false, .max_entries = 6});
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::format::csv::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::format::csv::read_errc::entry_limit));
    BOOST_TEST((error.code == bq::format::errc::entry_limit));
    BOOST_TEST(error.offset == 7u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 3u);
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::csv.write(
        bq::make_doc({{bq::append(""sv), {{bq::append(""sv), "abc"}}}}), out, {.header = false});
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
