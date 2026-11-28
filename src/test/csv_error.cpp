#include <bq/doc.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/csv/read.hpp>
#include <bq/format/csv/write.hpp>
#include <bq/format/error.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>

namespace {

using namespace std::string_view_literals;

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

BOOST_AUTO_TEST_SUITE(csv_error)

// Spec: Public API, errors (ADR 0032).
BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::csv::read_category().name()) == "bq.csv.read");
    BOOST_TEST(std::string_view(bq::csv::write_category().name()) == "bq.csv.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::csv::read_errc;
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unsupported_encoding, condition::unsupported));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_none(std::error_code(99, bq::csv::read_category())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::csv::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_none(std::error_code(99, bq::csv::write_category())));
}

BOOST_AUTO_TEST_CASE(codes_are_errors_with_messages_in_their_category) {
    std::error_code const read = bq::csv::read_errc::entry_limit;
    std::error_code const write = bq::csv::write_errc::sink_full;
    BOOST_TEST(static_cast<bool>(read));
    BOOST_TEST(static_cast<bool>(write));
    BOOST_TEST((read.category() == bq::csv::read_category()));
    BOOST_TEST((write.category() == bq::csv::write_category()));
    BOOST_TEST(!read.message().empty());
    BOOST_TEST(!write.message().empty());
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result =
        bq::csv::read(std::string_view("a,b\r\nc,d\n"), {.header = false, .max_entries = 6});
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::csv::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::csv::read_errc::entry_limit));
    BOOST_TEST((error.code == bq::format::errc::entry_limit));
    BOOST_TEST(error.offset == 7u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 3u);
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::csv::write(
        bq::make_doc({{bq::append(""sv), {{bq::append(""sv), "abc"}}}}), out, {.header = false});
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
