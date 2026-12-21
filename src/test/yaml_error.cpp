#include <bq/doc.hpp>
#include <bq/format/error.hpp>
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/error.hpp>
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

static_assert(std::is_same_v<bq::format::yaml::read_error, bq::format::text_read_error>);
static_assert(std::is_same_v<bq::format::yaml::write_error, bq::format::write_error>);

BOOST_AUTO_TEST_SUITE(yaml_error)

BOOST_AUTO_TEST_CASE(categories_have_the_format_names) {
    BOOST_TEST(std::string_view(bq::format::category<bq::format::yaml::read_errc>().name()) ==
               "bq.yaml.read");
    BOOST_TEST(std::string_view(bq::format::category<bq::format::yaml::write_errc>().name()) ==
               "bq.yaml.write");
}

BOOST_AUTO_TEST_CASE(each_read_code_maps_to_its_condition) {
    using bq::format::yaml::read_errc;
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
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::yaml::read_errc>())));
}

BOOST_AUTO_TEST_CASE(each_write_code_maps_to_its_condition) {
    using bq::format::yaml::write_errc;
    BOOST_TEST(matches_only(write_errc::sink_full, condition::sink_full));
    BOOST_TEST(matches_only(write_errc::invalid_value, condition::invalid_value));
    BOOST_TEST(matches_only(write_errc::invalid_option, condition::invalid_value));
    BOOST_TEST(
        matches_none(std::error_code(99, bq::format::category<bq::format::yaml::write_errc>())));
}

BOOST_AUTO_TEST_CASE(a_failed_read_reports_its_code_and_position) {
    auto const result = bq::yaml.read("a: 1\n*x : v\n");
    BOOST_TEST_REQUIRE(!result.has_value());
    bq::format::yaml::read_error const& error = result.error();
    BOOST_TEST((error.code == bq::format::yaml::read_errc::unknown_anchor));
    BOOST_TEST((error.code == bq::format::errc::syntax));
    BOOST_TEST(error.offset == 5u);
    BOOST_TEST(error.line == 2u);
    BOOST_TEST(error.column == 1u);
    bq::format::error const& common = error;
    BOOST_TEST((common.code == bq::format::errc::syntax));
}

BOOST_AUTO_TEST_CASE(a_failed_write_reports_its_code_and_offset) {
    std::array<char, 2> out{};
    auto const result = bq::yaml.write(bq::make_doc({{bq::self, "abc"}}), out);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == bq::format::errc::sink_full));
    BOOST_TEST(result.error().offset == 2u);
    BOOST_TEST(result.error().tree == nullptr);
}

BOOST_AUTO_TEST_CASE(each_read_code_has_its_enumerator_spelling_as_name) {
    using bq::format::yaml::read_errc;
    constexpr std::array<std::pair<read_errc, std::string_view>, 10> expected{{
        {read_errc::syntax, "syntax"},
        {read_errc::unexpected_end, "unexpected_end"},
        {read_errc::depth_limit, "depth_limit"},
        {read_errc::entry_limit, "entry_limit"},
        {read_errc::multiple_documents, "multiple_documents"},
        {read_errc::unsupported_key, "unsupported_key"},
        {read_errc::unsupported_encoding, "unsupported_encoding"},
        {read_errc::unknown_anchor, "unknown_anchor"},
        {read_errc::recursive_alias, "recursive_alias"},
        {read_errc::invalid_merge, "invalid_merge"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_write_code_has_its_enumerator_spelling_as_name) {
    using bq::format::yaml::write_errc;
    constexpr std::array<std::pair<write_errc, std::string_view>, 3> expected{{
        {write_errc::sink_full, "sink_full"},
        {write_errc::invalid_value, "invalid_value"},
        {write_errc::invalid_option, "invalid_option"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(each_dereference_code_has_its_enumerator_spelling_as_name) {
    using bq::format::yaml::dereference_errc;
    constexpr std::array<std::pair<dereference_errc, std::string_view>, 6> expected{{
        {dereference_errc::unknown_anchor, "unknown_anchor"},
        {dereference_errc::recursive_alias, "recursive_alias"},
        {dereference_errc::unsupported_key, "unsupported_key"},
        {dereference_errc::invalid_merge, "invalid_merge"},
        {dereference_errc::depth_limit, "depth_limit"},
        {dereference_errc::entry_limit, "entry_limit"},
    }};
    bq::test::check_error_names(expected);
}

BOOST_AUTO_TEST_CASE(categories_are_barraquito_categories) {
    bq::test::check_barraquito_categories<bq::format::yaml::read_errc, bq::format::yaml::write_errc,
                                          bq::format::yaml::dereference_errc>();
}

BOOST_AUTO_TEST_SUITE_END()
