#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/format/ubjson/error.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace {

using namespace std::string_view_literals;

using condition = bq::format::errc;

using bq::test::matches_none;
using bq::test::matches_only;

} // namespace

static_assert(std::is_same_v<bq::format::ubjson::read_error, bq::format::error>);
static_assert(std::is_same_v<bq::format::ubjson::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(ubjson_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::ubjson::read_errc>().name()) ==
               "bq.ubjson.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::ubjson::write_errc>().name()) ==
               "bq.ubjson.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::format::ubjson::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::trailing_data, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::ubjson::read_errc>())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::ubjson::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::ubjson::write_errc>())));
}

// A read error has its code and byte offset.
BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_byte_offset) {
    auto const result = bq::ubjson.read("[Si\x03"
                                        "ab"sv);
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::format::ubjson::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::format::ubjson::read_errc::unexpected_end));
    BOOST_TEST((error.code == bq::format::errc::syntax));
    BOOST_TEST(error.offset == 6u);
}

// A write error has its code and offset.
BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<std::byte, 2> out{};
    auto const result = bq::ubjson.write(bq::make_doc({{bq::self, "abc"}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::ubjson::write_errc::sink_full));
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::ubjson::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 5> expected{{
        {read_errc::syntax, "syntax"},
        {read_errc::unexpected_end, "unexpected_end"},
        {read_errc::trailing_data, "trailing_data"},
        {read_errc::depth_limit, "depth_limit"},
        {read_errc::entry_limit, "entry_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::ubjson::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 2> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::ubjson::read_errc,
                                          bq::format::ubjson::write_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
