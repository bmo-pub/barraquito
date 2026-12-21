#include <bq/format/bqd/error.hpp>
#include <bq/format/bqz.hpp>
#include <bq/format/bqz/error.hpp>
#include <bq/format/error.hpp>

#include "format_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>
#include <utility>

namespace {

using condition = bq::format::errc;
using read_errc = bq::format::bqz::read_errc;
using write_errc = bq::format::bqz::write_errc;
using bqd_errc = bq::format::bqd::read_errc;

} // namespace

static_assert(std::is_error_code_enum_v<read_errc>);
static_assert(std::is_error_code_enum_v<write_errc>);
static_assert(static_cast<int>(read_errc::syntax) == static_cast<int>(bqd_errc::syntax));
static_assert(static_cast<int>(read_errc::unexpected_end) ==
              static_cast<int>(bqd_errc::unexpected_end));
static_assert(static_cast<int>(read_errc::trailing_data) ==
              static_cast<int>(bqd_errc::trailing_data));
static_assert(static_cast<int>(read_errc::depth_limit) == static_cast<int>(bqd_errc::depth_limit));
static_assert(static_cast<int>(read_errc::entry_limit) == static_cast<int>(bqd_errc::entry_limit));
static_assert(static_cast<int>(read_errc::truncated_frame) == 6);
static_assert(static_cast<int>(read_errc::size_limit) == 12);
static_assert(static_cast<int>(write_errc::sink_full) == 1);
static_assert(static_cast<int>(write_errc::invalid_value) == 2);
static_assert(static_cast<int>(write_errc::invalid_option) == 3);

BOOST_AUTO_TEST_SUITE(bqz_error)

BOOST_AUTO_TEST_CASE(the_categories_have_their_names) {
    BOOST_TEST(std::string_view(bq::format::category<read_errc>().name()) == "bq.bqz.read");
    BOOST_TEST(std::string_view(bq::format::category<write_errc>().name()) == "bq.bqz.write");
    BOOST_TEST((&bq::format::category<read_errc>() != &bq::format::category<bqd_errc>()));
}

BOOST_AUTO_TEST_CASE(each_read_code_has_a_message_and_its_condition) {
    struct row {
        read_errc code;
        condition expected;
    };
    static constexpr row rows[] = {
        {read_errc::syntax, condition::syntax},
        {read_errc::unexpected_end, condition::syntax},
        {read_errc::trailing_data, condition::syntax},
        {read_errc::depth_limit, condition::depth_limit},
        {read_errc::entry_limit, condition::entry_limit},
        {read_errc::truncated_frame, condition::syntax},
        {read_errc::bad_frame, condition::syntax},
        {read_errc::bad_block, condition::syntax},
        {read_errc::checksum_mismatch, condition::syntax},
        {read_errc::size_mismatch, condition::syntax},
        {read_errc::unsupported_frame, condition::unsupported},
        {read_errc::size_limit, condition::size_limit},
    };
    for (auto const& [code, expected] : rows) {
        BOOST_TEST_CONTEXT("code " << static_cast<int>(code)) {
            std::error_code const error = code;
            BOOST_TEST(error.message() != "unknown error");
            BOOST_TEST(!error.message().empty());
            BOOST_TEST(bq::test::matches_only(error, expected));
        }
    }
}

BOOST_AUTO_TEST_CASE(the_bqd_codes_keep_their_bqd_messages) {
    for (auto const code : {bqd_errc::syntax, bqd_errc::unexpected_end, bqd_errc::trailing_data,
                            bqd_errc::depth_limit, bqd_errc::entry_limit}) {
        std::error_code const bqd = code;
        std::error_code const bqz = static_cast<read_errc>(code);
        BOOST_TEST(bqz.message() == bqd.message());
    }
}

BOOST_AUTO_TEST_CASE(each_write_code_has_a_message_and_its_condition) {
    std::error_code const full = write_errc::sink_full;
    std::error_code const invalid = write_errc::invalid_value;
    BOOST_TEST(bq::test::matches_only(full, condition::sink_full));
    BOOST_TEST(bq::test::matches_only(invalid, condition::invalid_value));
    BOOST_TEST(invalid.message() == "value cannot be written as bqz");
    std::error_code const option = write_errc::invalid_option;
    BOOST_TEST(bq::test::matches_only(option, condition::invalid_value));
    BOOST_TEST(option.message() == "invalid option value");
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::bqz::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 12> expected{{
        {read_errc::syntax, "syntax"},
        {read_errc::unexpected_end, "unexpected_end"},
        {read_errc::trailing_data, "trailing_data"},
        {read_errc::depth_limit, "depth_limit"},
        {read_errc::entry_limit, "entry_limit"},
        {read_errc::truncated_frame, "truncated_frame"},
        {read_errc::bad_frame, "bad_frame"},
        {read_errc::bad_block, "bad_block"},
        {read_errc::checksum_mismatch, "checksum_mismatch"},
        {read_errc::size_mismatch, "size_mismatch"},
        {read_errc::unsupported_frame, "unsupported_frame"},
        {read_errc::size_limit, "size_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::bqz::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 3> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
        {write_errc::invalid_option, "invalid_option"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::bqz::read_errc,
                                          bq::format::bqz::write_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
