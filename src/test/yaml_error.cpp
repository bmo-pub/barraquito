#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/yaml/error.hpp>
#include <bq/format/yaml/read.hpp>
#include <bq/format/yaml/write.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <string_view>
#include <system_error>

namespace {

using condition = bq::format::errc;

constexpr std::array all_conditions{condition::syntax,       condition::depth_limit,
                                    condition::entry_limit,  condition::invalid_text,
                                    condition::unsupported,  condition::invalid_value,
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

BOOST_AUTO_TEST_SUITE(yaml_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::yaml::read_category().name()) == "bq.yaml.read");
    BOOST_TEST(std::string_view(bq::yaml::write_category().name()) == "bq.yaml.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::yaml::read_errc;
    BOOST_TEST(matches_only(read_errc::syntax, condition::syntax));
    BOOST_TEST(matches_only(read_errc::unexpected_end, condition::syntax));
    BOOST_TEST(matches_only(read_errc::depth_limit, condition::depth_limit));
    BOOST_TEST(matches_only(read_errc::entry_limit, condition::entry_limit));
    BOOST_TEST(matches_only(read_errc::unknown_anchor, condition::syntax));
    BOOST_TEST(matches_only(read_errc::recursive_alias, condition::syntax));
    BOOST_TEST(matches_only(read_errc::invalid_merge, condition::syntax));
    BOOST_TEST(matches_only(read_errc::multiple_documents, condition::unsupported));
    BOOST_TEST(matches_only(read_errc::unsupported_key, condition::unsupported));
    BOOST_TEST(matches_only(read_errc::unsupported_encoding, condition::unsupported));
    BOOST_TEST(matches_none(std::error_code(99, bq::yaml::read_category())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::yaml::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_none(std::error_code(99, bq::yaml::write_category())));
}

BOOST_AUTO_TEST_CASE(codes_are_errors_with_messages_in_their_category) {
    std::error_code const read = bq::yaml::read_errc::syntax;
    std::error_code const write = bq::yaml::write_errc::sink_full;
    BOOST_TEST(static_cast<bool>(read));
    BOOST_TEST(static_cast<bool>(write));
    BOOST_TEST((read.category() == bq::yaml::read_category()));
    BOOST_TEST((write.category() == bq::yaml::write_category()));
    BOOST_TEST(!read.message().empty());
    BOOST_TEST(!write.message().empty());
    BOOST_TEST((make_error_code(bq::yaml::read_errc::depth_limit) == bq::yaml::read_errc::depth_limit));
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result = bq::yaml::read("a: 1\n*x : v\n");
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::yaml::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::yaml::read_errc::unknown_anchor));
    BOOST_TEST((error.code == bq::format::errc::syntax));
    BOOST_TEST(error.offset == 5u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 1u);
    bq::format::error const& common = error;
    BOOST_TEST((common.code == bq::format::errc::syntax));
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::yaml::write(bq::make_doc({{bq::self, "abc"}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
