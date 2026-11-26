#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/ue_ini/error.hpp>
#include <bq/format/ue_ini/read.hpp>
#include <bq/format/ue_ini/write.hpp>
#include <bq/make_tree.hpp>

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

BOOST_AUTO_TEST_SUITE(ue_ini_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::ue_ini::read_category().name()) == "bq.ue_ini.read");
    BOOST_TEST(std::string_view(bq::ue_ini::write_category().name()) == "bq.ue_ini.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    BOOST_TEST(matches_only(bq::ue_ini::read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_none(std::error_code(99, bq::ue_ini::read_category())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::ue_ini::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_text, condition::invalid_text));
    BOOST_TEST(matches_none(std::error_code(99, bq::ue_ini::write_category())));
}

BOOST_AUTO_TEST_CASE(codes_are_errors_with_messages_in_their_category) {
    std::error_code const read = bq::ue_ini::read_errc::entry_limit;
    std::error_code const write = bq::ue_ini::write_errc::sink_full;
    BOOST_TEST(static_cast<bool>(read));
    BOOST_TEST(static_cast<bool>(write));
    BOOST_TEST((read.category() == bq::ue_ini::read_category()));
    BOOST_TEST((write.category() == bq::ue_ini::write_category()));
    BOOST_TEST(!read.message().empty());
    BOOST_TEST(!write.message().empty());
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result = bq::ue_ini::read(std::string_view("[S]\nK=V\n"), {.max_entries = 2});
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::ue_ini::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::ue_ini::read_errc::entry_limit));
    BOOST_TEST((error.code == bq::format::errc::entry_limit));
    BOOST_TEST(error.offset == 4u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 1u);
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::ue_ini::write(bq::make_doc({{"Section", {}}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
