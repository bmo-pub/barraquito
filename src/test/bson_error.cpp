#include <bq/doc.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/error.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>

namespace {

using condition = bq::format::errc;

constexpr std::array all_conditions{condition::syntax,      condition::depth_limit,
                                    condition::entry_limit, condition::invalid_text,
                                    condition::unsupported, condition::invalid_value,
                                    condition::sink_full};

bool matches_only(std::error_code const& code, condition expected) {
    for (auto const other : all_conditions) {
        if ((code == other) != (other == expected)) {
            return false;
        }
    }
    return true;
}

bool matches_none(std::error_code const& code) {
    for (auto const other : all_conditions) {
        if (code == other) {
            return false;
        }
    }
    return true;
}

} // namespace

BOOST_AUTO_TEST_SUITE(bson_error)

// Spec "Public API": category names.
BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::bson::read_category().name()) == "bq.bson.read");
    BOOST_TEST(std::string_view(bq::bson::write_category().name()) == "bq.bson.write");
}

// Spec "Public API": each read code maps to its condition.
BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::bson::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::trailing_data, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_none(std::error_code(99, bq::bson::read_category())));
}

// Spec "Public API": each write code maps to its condition.
BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::bson::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(matches_none(std::error_code(99, bq::bson::write_category())));
}

// Spec "Public API": codes are `std::error_code`s of their category.
BOOST_AUTO_TEST_CASE(codes_are_errors_with_messages_in_their_category) {
    std::error_code const read = bq::bson::read_errc::trailing_data;
    std::error_code const write = bq::bson::write_errc::invalid_text;
    BOOST_TEST(static_cast<bool>(read));
    BOOST_TEST(static_cast<bool>(write));
    BOOST_TEST((read.category() == bq::bson::read_category()));
    BOOST_TEST((write.category() == bq::bson::write_category()));
    BOOST_TEST(!read.message().empty());
    BOOST_TEST(!write.message().empty());
}

BOOST_AUTO_TEST_SUITE_END()
