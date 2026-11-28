#include <bq/doc.hpp>
#include <bq/format/csv/read.hpp>
#include <bq/format/csv/write.hpp>
#include <bq/format/json/read.hpp>

#include "csv_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// csv-spectrum 2.0.0, https://github.com/max-mapper/csv-spectrum, BSD-2-Clause. No corpus text is
// copied into the repository. Each `csvs/<name>.csv` has a `json/<name>.json` twin.
std::filesystem::path const corpus_root = BQ_CORPUS_CSV_SPECTRUM;

constexpr std::size_t corpus_files = 12;

using skip_list = std::map<std::string, std::string_view, std::less<>>;

skip_list const twin_skipped = {
    {"location_coordinates",
     "the JSON twin is one object, not an array, and its Contact Phone Number (1234567890) "
     "differs from the CSV (2095257564)"},
};

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::filesystem::path csv_path(std::string const& name) {
    return corpus_root / "csvs" / (name + ".csv");
}

std::filesystem::path json_path(std::string const& name) {
    return corpus_root / "json" / (name + ".json");
}

std::vector<std::string> csv_names() {
    std::vector<std::string> names;
    for (auto const& entry : std::filesystem::directory_iterator(corpus_root / "csvs")) {
        if (!entry.is_regular_file() || entry.path().extension() != ".csv") {
            continue;
        }
        auto name = entry.path().stem().string();
        if (std::filesystem::is_regular_file(json_path(name))) {
            names.push_back(std::move(name));
        }
    }
    std::ranges::sort(names);
    BOOST_TEST_REQUIRE(names.size() == corpus_files, "dep/csv-spectrum must be at 2.0.0");
    return names;
}

} // namespace

BOOST_AUTO_TEST_SUITE(csv_corpus)

BOOST_AUTO_TEST_CASE(every_file_reads_with_a_header_as_its_json_twin) {
    std::size_t skips_found = 0;
    for (auto const& name : csv_names()) {
        if (twin_skipped.contains(name)) {
            ++skips_found;
            continue;
        }
        BOOST_TEST_CONTEXT(name) {
            auto const csv = bq::csv::read<bq::doc>(contents(csv_path(name)));
            BOOST_TEST_REQUIRE(csv.has_value());
            auto const json = bq::json::read<bq::doc>(contents(json_path(name)));
            BOOST_TEST_REQUIRE(json.has_value());
            BOOST_TEST((*csv == *json));
        }
    }
    BOOST_TEST(skips_found == twin_skipped.size(), "every skipped file must be found");
}

BOOST_AUTO_TEST_CASE(every_file_reads_back_from_its_written_text_as_the_same_document) {
    for (auto const& name : csv_names()) {
        BOOST_TEST_CONTEXT(name) {
            auto const document = bq::csv::read<bq::doc>(contents(csv_path(name)));
            BOOST_TEST_REQUIRE(document.has_value());
            auto const text = bq::test::csv::write_text(*document, {});
            BOOST_TEST_REQUIRE(text.has_value());
            auto const reread = bq::csv::read<bq::doc>(*text);
            BOOST_TEST_REQUIRE(reread.has_value());
            BOOST_TEST((*reread == *document));
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
