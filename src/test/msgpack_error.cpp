#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/msgpack/error.hpp>
#include <bq/format/msgpack/read.hpp>
#include <bq/format/msgpack/write.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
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

BOOST_AUTO_TEST_SUITE(msgpack_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::msgpack::read_category().name()) == "bq.msgpack.read");
    BOOST_TEST(std::string_view(bq::msgpack::write_category().name()) == "bq.msgpack.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::msgpack::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::trailing_data, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_only(read_errc::unsupported_key, condition::unsupported));
    BOOST_TEST(matches_none(std::error_code(99, bq::msgpack::read_category())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::msgpack::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_none(std::error_code(99, bq::msgpack::write_category())));
}

BOOST_AUTO_TEST_CASE(codes_are_errors_with_messages_in_their_category) {
    std::error_code const read = bq::msgpack::read_errc::trailing_data;
    std::error_code const write = bq::msgpack::write_errc::sink_full;
    BOOST_TEST(static_cast<bool>(read));
    BOOST_TEST(static_cast<bool>(write));
    BOOST_TEST((read.category() == bq::msgpack::read_category()));
    BOOST_TEST((write.category() == bq::msgpack::write_category()));
    BOOST_TEST(!read.message().empty());
    BOOST_TEST(!write.message().empty());
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_byte_offset) {
    auto const result = bq::msgpack::read("\x92\xa1"sv);
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::msgpack::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::msgpack::read_errc::unexpected_end));
    BOOST_TEST((error.code == bq::format::errc::syntax));
    BOOST_TEST(error.offset == 2u);
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<std::byte, 2> out{};
    auto const result = bq::msgpack::write(bq::make_doc({{bq::self, "abc"}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::msgpack::write_errc::sink_full));
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
