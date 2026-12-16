#include "../benchmark/filters.hpp"

#include <boost/test/unit_test.hpp>

#include <string>
#include <vector>

namespace {

namespace benchmark = bq::benchmark;

std::string unmatched(benchmark::filter const& f, std::vector<std::string> const& names) {
    return f.unmatched(names).value_or("");
}

} // namespace

BOOST_AUTO_TEST_SUITE(benchmark_filters)

BOOST_AUTO_TEST_CASE(a_glob_matches_the_whole_name_with_star_and_question_mark) {
    BOOST_TEST(benchmark::glob_matches("bqd", "bqd"));
    BOOST_TEST(!benchmark::glob_matches("bqd", "bqz"));
    BOOST_TEST(!benchmark::glob_matches("bq", "bq-arena"));
    BOOST_TEST(benchmark::glob_matches("bq*", "bq-arena"));
    BOOST_TEST(benchmark::glob_matches("*+lz4", "json+lz4"));
    BOOST_TEST(benchmark::glob_matches("bq?", "bqz"));
    BOOST_TEST(!benchmark::glob_matches("bq?", "bq"));
    BOOST_TEST(benchmark::glob_matches("third-party/*", "third-party/nested"));
    BOOST_TEST(benchmark::glob_matches("*a*b*", "xaybz"));
    BOOST_TEST(!benchmark::glob_matches("*a*b", "xaybz"));
    BOOST_TEST(benchmark::glob_matches("*", ""));
}

BOOST_AUTO_TEST_CASE(a_filter_is_a_comma_separated_list_of_globs) {
    auto const f = benchmark::parse_filter("formats", "bqd,json*");

    BOOST_TEST(f.matches("bqd"));
    BOOST_TEST(f.matches("json+lz4"));
    BOOST_TEST(!f.matches("bqz"));
}

BOOST_AUTO_TEST_CASE(no_filter_matches_everything) {
    benchmark::filter const f{};

    BOOST_TEST(f.matches("anything"));
    BOOST_TEST(!f.unmatched({}));
}

BOOST_AUTO_TEST_CASE(a_glob_that_matches_no_name_is_an_error_that_names_option_and_glob) {
    auto const f = benchmark::parse_filter("formats", "bqd,bqx");

    auto const message = unmatched(f, {"bqd", "bqz"});

    BOOST_TEST(message.find("--formats") != std::string::npos, message);
    BOOST_TEST(message.find("bqx") != std::string::npos, message);
    BOOST_TEST(unmatched(f, {"bqd", "bqx"}).empty());
}

BOOST_AUTO_TEST_CASE(a_row_is_selected_by_its_format_and_its_library) {
    auto const formats = benchmark::parse_filter("formats", "json*");
    auto const libraries = benchmark::parse_filter("libraries", "bq,rapidjson");

    BOOST_TEST(benchmark::row_selected("json:bq", formats, libraries));
    BOOST_TEST(benchmark::row_selected("json+lz4:rapidjson", formats, libraries));
    BOOST_TEST(!benchmark::row_selected("json:bq-arena", formats, libraries));
    BOOST_TEST(!benchmark::row_selected("bqd:bq", formats, libraries));
}

BOOST_AUTO_TEST_CASE(a_library_glob_matches_the_library_with_or_without_its_thread_suffix) {
    auto const formats = benchmark::parse_filter("formats", "bqz");
    auto const libraries = benchmark::parse_filter("libraries", "bq");

    BOOST_TEST(benchmark::row_selected("bqz:bq/1", formats, libraries));
    BOOST_TEST(benchmark::row_selected("bqz:bq/8", formats, libraries));
    BOOST_TEST(!benchmark::row_selected("bqz:bq-view/8", formats, libraries));
    BOOST_TEST(benchmark::row_selected("bqz:bq/8", formats,
                                       benchmark::parse_filter("libraries", "bq/8")));
    BOOST_TEST(!benchmark::row_selected("bqz:bq/1", formats,
                                        benchmark::parse_filter("libraries", "bq/8")));
}

BOOST_AUTO_TEST_SUITE_END()
