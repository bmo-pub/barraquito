#include <bq/format/error.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <system_error>

BOOST_AUTO_TEST_SUITE(format_error)

BOOST_AUTO_TEST_CASE(the_shared_conditions_have_their_own_category) {
    BOOST_TEST(std::string_view(bq::format::category().name()) == "bq.format");
    std::error_condition const condition = bq::format::errc::sink_full;
    BOOST_TEST((condition.category() == bq::format::category()));
    BOOST_TEST(!condition.message().empty());
    BOOST_TEST(static_cast<bool>(condition));
}

BOOST_AUTO_TEST_CASE(errors_compare_by_code_and_offset) {
    std::error_code const code(1, bq::format::category());
    BOOST_TEST((bq::format::error{code, 3} == bq::format::error{code, 3}));
    BOOST_TEST((bq::format::error{code, 3} != bq::format::error{code, 4}));
    BOOST_TEST((bq::format::error{code, 3} != bq::format::error{{}, 3}));
}

BOOST_AUTO_TEST_SUITE_END()
