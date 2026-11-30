#include <bq/doc.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/error.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace {

using condition = bq::format::errc;

using bq::test::matches_none;
using bq::test::matches_only;

} // namespace

static_assert(std::is_same_v<bq::format::bson::read_error, bq::format::error>);
static_assert(std::is_same_v<bq::format::bson::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(bson_error)

// Spec "Public API": category names.
BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::bson::read_errc>().name()) ==
               "bq.bson.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::bson::write_errc>().name()) ==
               "bq.bson.write");
}

// Spec "Public API": each read code maps to its condition.
BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::format::bson::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::trailing_data, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::bson::read_errc>())));
}

// Spec "Public API": each write code maps to its condition.
BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::bson::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::bson::write_errc>())));
}

BOOST_AUTO_TEST_SUITE_END()
