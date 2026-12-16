#include "../benchmark/inputs.hpp"
#include "file_support.hpp"

#include <boost/test/unit_test.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace benchmark = bq::benchmark;
using bq::test::scratch_directory;

benchmark::input input_named(benchmark::inventory const& found, std::string const& name) {
    for (auto const& input : found.inputs) {
        if (input.name == name) {
            return input;
        }
    }
    BOOST_FAIL("no input " + name);
    throw;
}

} // namespace

BOOST_AUTO_TEST_SUITE(benchmark_inputs)

BOOST_AUTO_TEST_CASE(the_source_of_a_stem_is_its_file_of_the_highest_priority) {
    scratch_directory data;
    data.write("events.xml", "x");
    data.write("events.json", "j");
    data.write("events.msgpack", "m");

    auto const found = benchmark::scan(data.path());

    BOOST_TEST(found.inputs.size() == 1u);
    auto const events = input_named(found, "events");
    BOOST_TEST(events.source == "msgpack");
    BOOST_TEST(events.files.size() == 3u);
    BOOST_TEST(events.files.at("json") == data.file("events.json"));
}

BOOST_AUTO_TEST_CASE(lz4_variants_are_measured_but_never_a_source) {
    scratch_directory data;
    data.write("canada.json.lz4", "l");
    data.write("canada.xml", "x");
    data.write("orphan.msgpack.lz4", "l");

    auto const found = benchmark::scan(data.path());

    auto const canada = input_named(found, "canada");
    BOOST_TEST(canada.source == "xml");
    BOOST_TEST(canada.files.at("json+lz4") == data.file("canada.json.lz4"));
    BOOST_TEST(input_named(found, "orphan").source == "");
    BOOST_TEST(found.ignored.empty());
}

BOOST_AUTO_TEST_CASE(stems_in_sub_folders_are_named_by_their_path_and_keep_their_dots) {
    scratch_directory data;
    std::filesystem::create_directories(data.file("boost-json/deep"));
    data.write("regular.anim.bqd", "b");
    data.write("boost-json/mesh.pretty.json", "j");
    data.write("boost-json/deep/mesh.pretty.json", "j");

    auto const found = benchmark::scan(data.path());

    std::vector<std::string> names;
    for (auto const& input : found.inputs) {
        names.push_back(input.name);
    }
    std::vector<std::string> const expected{"boost-json/deep/mesh.pretty", "boost-json/mesh.pretty",
                                            "regular.anim"};
    BOOST_TEST(names == expected, boost::test_tools::per_element());
    BOOST_TEST(input_named(found, "regular.anim").source == "bqd");
}

BOOST_AUTO_TEST_CASE(readmes_and_licenses_are_skipped_and_other_unknown_files_are_named) {
    scratch_directory data;
    std::filesystem::create_directories(data.file("boost-json"));
    data.write("README.md", "r");
    data.write("boost-json/LICENSE_1_0.txt", "l");
    data.write("boost-json/notes.txt", "n");
    data.write("base.yaml", "y");
    data.write("base.bqd", "b");

    auto const found = benchmark::scan(data.path());

    std::vector<std::string> const expected{"base.yaml", "boost-json/notes.txt"};
    BOOST_TEST(found.ignored == expected, boost::test_tools::per_element());
    BOOST_TEST(found.inputs.size() == 1u);
}

BOOST_AUTO_TEST_CASE(the_data_folder_is_the_option_then_data_next_to_the_program_then_built_in) {
    scratch_directory place;
    auto const program = place.file("bin/benchmark");
    auto const built_in = place.file("dep/benchmark-data");
    std::filesystem::create_directories(built_in);

    BOOST_TEST(benchmark::find_data_folder(place.file("mine"), program, built_in).value_or("") ==
               place.file("mine"));
    BOOST_TEST(benchmark::find_data_folder(std::nullopt, program, built_in).value_or("") == built_in);
    std::filesystem::create_directories(place.file("bin/data"));
    BOOST_TEST(benchmark::find_data_folder(std::nullopt, program, built_in).value_or("") ==
               place.file("bin/data"));
}

BOOST_AUTO_TEST_CASE(no_data_folder_is_found_when_the_built_in_one_is_missing) {
    scratch_directory place;
    BOOST_TEST(!benchmark::find_data_folder(std::nullopt, place.file("bin/benchmark"),
                                            place.file("dep/benchmark-data")));
}

BOOST_AUTO_TEST_CASE(every_missing_format_of_a_stem_is_made_next_to_its_source) {
    scratch_directory data;
    std::filesystem::create_directories(data.file("boost-json"));
    data.write("boost-json/mesh.pretty.json", "j");
    data.write("boost-json/mesh.pretty.xml", "x");
    std::vector<std::string_view> const buildable{"bqd", "bqz", "json", "msgpack", "xml",
                                                  "json+lz4"};

    auto const found = benchmark::scan(data.path());
    auto const missing = benchmark::missing_files(input_named(found, "boost-json/mesh.pretty"),
                                                  buildable);

    std::vector<std::string> names;
    for (auto const& file : missing) {
        names.push_back(std::string(file.format) + " " +
                        file.path.lexically_relative(data.path()).generic_string());
    }
    std::vector<std::string> const expected{
        "bqd boost-json/mesh.pretty.bqd", "bqz boost-json/mesh.pretty.bqz",
        "msgpack boost-json/mesh.pretty.msgpack", "json+lz4 boost-json/mesh.pretty.json.lz4"};
    BOOST_TEST(names == expected, boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(a_stem_without_a_source_makes_nothing) {
    scratch_directory data;
    data.write("orphan.msgpack.lz4", "l");
    std::vector<std::string_view> const buildable{"bqd", "msgpack"};

    auto const found = benchmark::scan(data.path());

    BOOST_TEST(benchmark::missing_files(input_named(found, "orphan"), buildable).empty());
}

BOOST_AUTO_TEST_SUITE_END()
