#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/xml.hpp>
#include <bq/format/xml/error.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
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

static_assert(std::is_same_v<bq::format::xml::read_error, bq::format::text_read_error>);
static_assert(std::is_same_v<bq::format::xml::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(xml_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::xml::read_errc>().name()) ==
               "bq.xml.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::xml::write_errc>().name()) ==
               "bq.xml.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::format::xml::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_only(read_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(matches_only(read_errc::unsupported_encoding, condition::unsupported));
    BOOST_TEST(matches_only(read_errc::unsupported_entity, condition::unsupported));
    BOOST_TEST(matches_none(read_errc::entity_limit));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::xml::read_errc>())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::xml::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(matches_only(write_errc::invalid_option, condition::invalid_value));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::xml::write_errc>())));
}

// Positions. Expat reports a tag mismatch at the end tag's name.
BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result = bq::xml.read("<a>\n  <b></c>\n</a>"sv);
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::format::xml::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::format::xml::read_errc::syntax));
    BOOST_TEST((error.code == bq::format::errc::syntax));
    BOOST_TEST(error.offset == 11u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 8u);
}

// `sink_full` with offset = bytes written.
BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 5> out{};
    auto const result = bq::xml.write(bq::make_doc({{"abc", "text"}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::xml::write_errc::sink_full));
    BOOST_TEST(result.error().offset == 5u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::xml::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 8> expected{{
        {read_errc::syntax, "syntax"},
        {read_errc::unexpected_end, "unexpected_end"},
        {read_errc::depth_limit, "depth_limit"},
        {read_errc::entry_limit, "entry_limit"},
        {read_errc::invalid_text, "invalid_text"},
        {read_errc::unsupported_encoding, "unsupported_encoding"},
        {read_errc::unsupported_entity, "unsupported_entity"},
        {read_errc::entity_limit, "entity_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::xml::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 4> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
        {write_errc::invalid_text, "invalid_text"},
        {write_errc::invalid_option, "invalid_option"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::xml::read_errc,
                                          bq::format::xml::write_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
