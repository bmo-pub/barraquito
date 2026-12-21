#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/ue_ini.hpp>
#include <bq/format/ue_ini/error.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace {

using condition = bq::format::errc;

using bq::test::matches_none;
using bq::test::matches_only;

} // namespace

static_assert(std::is_same_v<bq::format::ue_ini::read_error, bq::format::text_read_error>);
static_assert(std::is_same_v<bq::format::ue_ini::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(ue_ini_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::ue_ini::read_errc>().name()) ==
               "bq.ue_ini.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::ue_ini::write_errc>().name()) ==
               "bq.ue_ini.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    BOOST_TEST(matches_only(bq::format::ue_ini::read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::ue_ini::read_errc>())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::ue_ini::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::ue_ini::write_errc>())));
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result = bq::ue_ini.read(std::string_view("[S]\nK=V\n"), {.max_entries = 2});
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::format::ue_ini::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::format::ue_ini::read_errc::entry_limit));
    BOOST_TEST((error.code == bq::format::errc::entry_limit));
    BOOST_TEST(error.offset == 4u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 1u);
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::ue_ini.write(bq::make_doc({{"Section", {}}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::ue_ini::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 1> expected{{
        {read_errc::entry_limit, "entry_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::ue_ini::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 3> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
        {write_errc::invalid_text, "invalid_text"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::ue_ini::read_errc,
                                          bq::format::ue_ini::write_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
