#include "../benchmark/run_options.hpp"

#include <boost/test/unit_test.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace benchmark = bq::benchmark;

benchmark::run_options parsed(std::vector<std::string> const& arguments) {
    auto result = benchmark::parse_command_line(arguments);
    BOOST_TEST_REQUIRE(result.has_value(), (result ? std::string() : result.error()));
    return *result;
}

std::string error_of(std::vector<std::string> const& arguments) {
    auto const result = benchmark::parse_command_line(arguments);
    BOOST_TEST_REQUIRE(!result.has_value());
    return result.error();
}

} // namespace

BOOST_AUTO_TEST_SUITE(benchmark_run_options)

BOOST_AUTO_TEST_CASE(no_arguments_give_the_full_timing_and_no_folder_or_file) {
    auto const options = parsed({});

    BOOST_TEST(options.timing.rounds == 5);
    BOOST_TEST(options.timing.min_seconds == 0.15);
    BOOST_TEST(options.timing.warmup_seconds == 0.1);
    BOOST_TEST(!options.quick);
    BOOST_TEST(options.data.empty());
    BOOST_TEST(!options.out);
    BOOST_TEST(options.threads >= 1u);
}

BOOST_AUTO_TEST_CASE(quick_is_three_rounds_of_005_s_with_005_s_warm_up) {
    auto const options = parsed({"--quick"});

    BOOST_TEST(options.quick);
    BOOST_TEST(options.timing.rounds == 3);
    BOOST_TEST(options.timing.min_seconds == 0.05);
    BOOST_TEST(options.timing.warmup_seconds == 0.05);
}

BOOST_AUTO_TEST_CASE(explicit_timing_values_override_quick) {
    auto const options = parsed({"--quick", "--rounds=1", "--min-time=0.02", "--warmup=0"});

    BOOST_TEST(options.timing.rounds == 1);
    BOOST_TEST(options.timing.min_seconds == 0.02);
    BOOST_TEST(options.timing.warmup_seconds == 0);
}

BOOST_AUTO_TEST_CASE(data_out_and_threads_take_values) {
    auto const options = parsed({"--data=samples", "--out", "-", "--threads=3"});

    std::vector<std::filesystem::path> const data{"samples"};
    BOOST_TEST(options.data == data, boost::test_tools::per_element());
    BOOST_TEST(options.out.value_or("") == std::filesystem::path("-"));
    BOOST_TEST(options.threads == 3u);
}

BOOST_AUTO_TEST_CASE(data_can_be_given_more_than_once) {
    auto const options = parsed({"--data=samples", "--data", "boost-json-data"});

    std::vector<std::filesystem::path> const data{"samples", "boost-json-data"};
    BOOST_TEST(options.data == data, boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(an_unknown_option_is_an_error_that_names_it) {
    BOOST_TEST(error_of({"--fast"}).find("--fast") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(values_out_of_range_are_errors_that_name_the_option) {
    BOOST_TEST(error_of({"--rounds=0"}).find("--rounds") != std::string::npos);
    BOOST_TEST(error_of({"--min-time=-1"}).find("--min-time") != std::string::npos);
    BOOST_TEST(error_of({"--warmup=-1"}).find("--warmup") != std::string::npos);
    BOOST_TEST(error_of({"--threads=0"}).find("--threads") != std::string::npos);
    BOOST_TEST(error_of({"--rounds=many"}).find("--rounds") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(no_arguments_select_every_row_without_diagnostics_or_pinning) {
    auto const options = parsed({});

    BOOST_TEST(options.load);
    BOOST_TEST(options.save);
    BOOST_TEST(!options.diagnostics);
    BOOST_TEST(!options.cpu);
    BOOST_TEST(options.inputs.matches("any/stem"));
    BOOST_TEST(options.formats.matches("bqd"));
    BOOST_TEST(options.libraries.matches("rapidjson"));
}

BOOST_AUTO_TEST_CASE(filters_diagnostics_and_cpu_take_values) {
    auto const options = parsed({"--inputs=base,third-party/*", "--formats=bqd,bqz",
                                  "--libraries=bq*", "--no-save", "--diagnostics", "--cpu=2"});

    BOOST_TEST(options.inputs.matches("base"));
    BOOST_TEST(options.inputs.matches("third-party/nested"));
    BOOST_TEST(!options.inputs.matches("tiny"));
    BOOST_TEST(options.formats.matches("bqz"));
    BOOST_TEST(!options.formats.matches("json"));
    BOOST_TEST(options.libraries.matches("bq-arena"));
    BOOST_TEST(!options.libraries.matches("rapidjson"));
    BOOST_TEST(options.load);
    BOOST_TEST(!options.save);
    BOOST_TEST(options.diagnostics);
    BOOST_TEST(options.cpu.value_or(-1) == 2);
}

BOOST_AUTO_TEST_CASE(no_load_and_no_save_together_are_an_error) {
    auto const message = error_of({"--no-load", "--no-save"});

    BOOST_TEST(message.find("--no-load") != std::string::npos, message);
    BOOST_TEST(message.find("--no-save") != std::string::npos, message);
}

BOOST_AUTO_TEST_CASE(an_empty_glob_is_an_error_that_names_the_filter) {
    BOOST_TEST(error_of({"--formats=bqd,"}).find("--formats") != std::string::npos);
    BOOST_TEST(error_of({"--inputs="}).find("--inputs") != std::string::npos);
    BOOST_TEST(error_of({"--cpu=-1"}).find("--cpu") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(help_is_asked_for_with_help) {
    BOOST_TEST(parsed({"--help"}).help);
    BOOST_TEST(benchmark::usage().find("--quick") != std::string::npos);
}

BOOST_AUTO_TEST_SUITE_END()
