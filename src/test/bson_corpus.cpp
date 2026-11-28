#include <bq/doc.hpp>
#include <bq/format/bson/read.hpp>
#include <bq/format/bson/write.hpp>
#include <bq/format/json/read.hpp>
#include <bq/format/profile.hpp>

#include "bson_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string_view text_of(bq::doc const& tree) {
    return bq::test::binary::text_of(tree.payload());
}

std::string hex_of(std::string_view data) {
    return bq::test::binary::hex(std::as_bytes(std::span(data)));
}

std::optional<std::string_view> member(bq::doc const& tree, std::string_view key) {
    auto const found = tree.children().find(key);
    if (found == tree.children().end()) {
        return std::nullopt;
    }
    return text_of(found->second);
}

using skip_list = std::map<std::string, std::string_view, std::less<>>;

// mongodb/specifications, https://github.com/mongodb/specifications, `source/bson-corpus` at
// 4597fe9d19640643419df4c216403787a31f81e4. License CC BY-NC-SA 3.0, so no case is copied into
// inline tests. Each `tests/<type>.json` holds `valid` cases (`canonical_bson`, maybe
// `degenerate_bson`, hex) and `decodeErrors` cases (`bson`, hex). Extended JSON fields,
// `converted_bson` and `parseErrors` are not used.
std::filesystem::path const bson_corpus_tests =
    std::filesystem::path(BQ_CORPUS_BSON_CORPUS) / "source" / "bson-corpus" / "tests";

constexpr std::size_t bson_corpus_files = 31;
constexpr std::size_t bson_corpus_valid = 731;
constexpr std::size_t bson_corpus_degenerate = 4;
constexpr std::size_t bson_corpus_decode_errors = 75;

struct bson_case {
    std::string name;
    std::string canonical;
    std::optional<std::string> degenerate;
};

struct bson_corpus {
    std::vector<bson_case> valid;
    std::vector<bson_case> decode_errors;
};

bson_corpus load_bson_corpus() {
    std::vector<std::filesystem::path> files;
    for (auto const& entry : std::filesystem::directory_iterator(bson_corpus_tests)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    BOOST_TEST_REQUIRE(files.size() == bson_corpus_files, "dep/bson-corpus must be at 4597fe9");
    bson_corpus corpus;
    for (auto const& path : files) {
        auto const suite = bq::json::read<bq::doc>(contents(path));
        BOOST_TEST_REQUIRE(suite.has_value(), path.string());
        auto const file = path.filename().string();
        auto const cases = [&](std::string_view group, std::string_view field,
                               std::vector<bson_case>& out) {
            auto const found = suite->children().find(group);
            if (found == suite->children().end()) {
                return;
            }
            for (auto const& [ignored, test] : found->second.children()) {
                auto const description = member(test, "description");
                auto const bson = member(test, field);
                BOOST_TEST_REQUIRE((description && bson), file);
                bson_case entry{file + ": " + std::string(*description),
                                bq::test::binary::bytes(*bson), std::nullopt};
                if (auto const degenerate = member(test, "degenerate_bson")) {
                    entry.degenerate = bq::test::binary::bytes(*degenerate);
                }
                out.push_back(std::move(entry));
            }
        };
        cases("valid", "canonical_bson", corpus.valid);
        cases("decodeErrors", "bson", corpus.decode_errors);
    }
    return corpus;
}

// Cases by `<file>: <description>`, each with its reason. `lossy` cases whose bytes survive the
// round trip are not skipped. No `degenerate_bson` holds a decimal128 at this commit, so no case
// needs the decimal128 skip (its raw hex would write back the degenerate bits).
skip_list const interop_skipped = {
    {"double.json: NaN with payload",
     "lossy: a double folds every NaN to `nan`, so its payload bits are not kept"},
};

bool written_as(bq::doc const& tree, std::string_view expected) {
    auto const written = bq::test::bson::written_hex<bq::format::interop_t>(tree);
    BOOST_TEST(written == hex_of(expected));
    return written == hex_of(expected);
}

void check_interop(bson_case const& test) {
    auto const canonical = bq::test::bson::interop_read<bq::doc>(test.canonical);
    BOOST_TEST_REQUIRE(canonical.has_value());
    written_as(*canonical, test.canonical);
    if (test.degenerate) {
        BOOST_TEST_CONTEXT("degenerate_bson") {
            auto const degenerate = bq::test::bson::interop_read<bq::doc>(*test.degenerate);
            BOOST_TEST_REQUIRE(degenerate.has_value());
            written_as(*degenerate, test.canonical);
        }
    }
}

void check_native(bson_case const& test) {
    auto const read = bq::test::bson::read<bq::doc>(test.canonical);
    BOOST_TEST_REQUIRE(read.has_value());
    auto const written = bq::test::bson::write_bytes(*read);
    BOOST_TEST_REQUIRE(written.has_value());
    auto const reread = bq::test::bson::read<bq::doc>(bq::test::binary::text_of(*written));
    BOOST_TEST((reread.has_value() && *reread == *read));
}

void check_decode_error(bson_case const& test) {
    BOOST_TEST(!bq::bson::read<bq::doc>(test.canonical, bq::format::native).has_value());
    BOOST_TEST(!bq::bson::read<bq::doc>(test.canonical, bq::format::interop).has_value());
}

#ifdef BQ_CORPUS_JSON_TEST_DATA

// nlohmann/json_test_data, https://github.com/nlohmann/json_test_data, tag v3.2.0. The repository
// has no license file, so no file content is copied into inline tests. Each `<name>.json.bson` is
// the BSON form of the `<name>.json` file next to it.
std::filesystem::path const json_test_data_root = BQ_CORPUS_JSON_TEST_DATA;

constexpr std::size_t json_test_data_files = 6;

// Paths relative to the corpus root, sorted.
std::vector<std::string> bson_files() {
    std::vector<std::string> names;
    for (auto const& entry : std::filesystem::recursive_directory_iterator(json_test_data_root)) {
        if (entry.is_regular_file() && entry.path().extension() == ".bson") {
            names.push_back(entry.path().lexically_relative(json_test_data_root).generic_string());
        }
    }
    std::ranges::sort(names);
    return names;
}

// Files that are not checked, by path, each with its reason.
skip_list const json_test_data_skipped = {};

template <class Check>
void for_each_bson_file(Check check) {
    auto const names = bson_files();
    BOOST_TEST_REQUIRE(names.size() == json_test_data_files,
                       "dep/json_test_data must be at v3.2.0");
    std::size_t skips_found = 0;
    for (auto const& name : names) {
        if (json_test_data_skipped.contains(name)) {
            ++skips_found;
            continue;
        }
        BOOST_TEST_CONTEXT(name) {
            check(json_test_data_root / name);
        }
    }
    BOOST_TEST(skips_found == json_test_data_skipped.size(), "every skipped file must be found");
}

#endif

} // namespace

BOOST_AUTO_TEST_SUITE(bson_corpus)

BOOST_AUTO_TEST_CASE(the_bson_corpus_has_its_pinned_case_counts) {
    auto const corpus = load_bson_corpus();
    BOOST_TEST(corpus.valid.size() == bson_corpus_valid);
    BOOST_TEST(std::ranges::count_if(corpus.valid, [](bson_case const& test) {
                   return test.degenerate.has_value();
               }) == bson_corpus_degenerate);
    BOOST_TEST(corpus.decode_errors.size() == bson_corpus_decode_errors);
}

BOOST_AUTO_TEST_CASE(interop_writes_every_valid_case_back_as_its_canonical_bytes) {
    std::set<std::string_view> skips_found;
    for (auto const& test : load_bson_corpus().valid) {
        if (interop_skipped.contains(test.name)) {
            skips_found.insert(interop_skipped.find(test.name)->first);
            continue;
        }
        BOOST_TEST_CONTEXT(test.name << ": " << hex_of(test.canonical)) {
            check_interop(test);
        }
    }
    BOOST_TEST(skips_found.size() == interop_skipped.size(), "every skipped case must be found");
}

BOOST_AUTO_TEST_CASE(native_reads_every_valid_case_to_a_document_that_round_trips) {
    for (auto const& test : load_bson_corpus().valid) {
        BOOST_TEST_CONTEXT(test.name << ": " << hex_of(test.canonical)) {
            check_native(test);
        }
    }
}

BOOST_AUTO_TEST_CASE(every_decode_error_case_fails_in_both_profiles) {
    for (auto const& test : load_bson_corpus().decode_errors) {
        BOOST_TEST_CONTEXT(test.name << ": " << hex_of(test.canonical)) {
            check_decode_error(test);
        }
    }
}

#ifdef BQ_CORPUS_JSON_TEST_DATA

BOOST_AUTO_TEST_CASE(interop_writes_every_json_test_data_file_back_byte_for_byte) {
    for_each_bson_file([](std::filesystem::path const& path) {
        auto const data = contents(path);
        auto const read = bq::test::bson::interop_read<bq::doc>(data);
        BOOST_TEST_REQUIRE(read.has_value());
        written_as(*read, data);
    });
}

BOOST_AUTO_TEST_CASE(native_reads_every_json_test_data_file_to_the_document_of_its_json_twin) {
    for_each_bson_file([](std::filesystem::path const& path) {
        auto const bson = bq::test::bson::read<bq::doc>(contents(path));
        BOOST_TEST_REQUIRE(bson.has_value());
        auto const json_path = std::filesystem::path(path).replace_extension();
        auto const json = bq::json::read<bq::doc>(contents(json_path));
        BOOST_TEST_REQUIRE(json.has_value(), json_path.string());
        BOOST_TEST(bq::test::binary::equal_up_to_numbers(*bson, *json));
    });
}

#endif

BOOST_AUTO_TEST_SUITE_END()
