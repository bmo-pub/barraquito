#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/error.hpp>
#include <bq/format/json.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

// yaml-test-suite, `data` branch: one folder per test ID, or per ID one folder per numbered
// sub-case. A case holds `in.yaml`; `error` marks input that must fail. `name/` and `tags/` are
// indexes of symbolic links to the same folders.
struct test_case {
    std::string id;
    std::filesystem::path folder;

    bool has(char const* file) const { return std::filesystem::exists(folder / file); }
};

std::vector<test_case> test_cases() {
    std::filesystem::path const root = BQ_CORPUS_YAML_TEST_SUITE;
    std::vector<test_case> cases;
    for (auto const& test : std::filesystem::directory_iterator(root)) {
        auto const id = test.path().filename().string();
        if (!test.is_directory() || id.starts_with('.') || id == "name" || id == "tags") {
            continue;
        }
        if (std::filesystem::exists(test.path() / "in.yaml")) {
            cases.push_back({id, test.path()});
            continue;
        }
        for (auto const& sub_case : std::filesystem::directory_iterator(test.path())) {
            if (std::filesystem::exists(sub_case.path() / "in.yaml")) {
                cases.push_back({id + '/' + sub_case.path().filename().string(), sub_case.path()});
            }
        }
    }
    std::ranges::sort(cases, {}, &test_case::id);
    return cases;
}

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The handler and the Tree recurse once per level (doc/reference/api/tree.md).
constexpr bq::format::yaml::read_options corpus_options{.max_depth = 1000};

template <class Profile>
std::expected<bq::doc, bq::format::yaml::read_error> read(std::string const& text,
                                                          Profile profile) {
    return bq::yaml.read<bq::doc>(text, profile, corpus_options);
}

// Cases whose expected result this reader cannot meet, by test ID. Only parser differences
// (rapidyaml 0.16.0 accepts or rejects the input itself) and mapping differences (YAML 1.2 rules
// that the Document mapping replaces on purpose) belong here.
std::map<std::string, std::string, std::less<>> const skipped_cases = {
    {"6BCT", "rapidyaml rejects a tab after `foo:` and after a nested `-` indicator"},
    {"DC7X", "rapidyaml rejects a tab after `seq:` before its block sequence"},
    {"J3BT", "rapidyaml rejects a tab after a block scalar indicator: `block:\\t|`"},
    {"Y79Y/004", "rapidyaml accepts a tab after a block sequence indicator: `-\\t-`"},
    {"Y79Y/006", "rapidyaml accepts a tab after an explicit key indicator: `?\\t-`"},
    {"Y79Y/008", "rapidyaml accepts a tab after an explicit key indicator: `?\\tkey:`"},
    {"Y79Y/010", "rapidyaml reads `-\\t-1` as the plain scalar `-\\t-1`, not a sequence"},
    {"A2M4", "rapidyaml reads the value `-\\tb ...` as a plain scalar, not a sequence"},
    {"K54U", "rapidyaml reads `---\\tscalar` as the plain scalar `---\\tscalar`"},
    {"565N", "mapping: the YAML Native Profile reads `!!binary` as bytes; in.json "
             "has the base64 text"},
};

template <class Result>
bool is_unsupported(Result const& result) {
    return !result.has_value() && result.error().code == bq::format::errc::unsupported;
}

bool is_blank(std::string_view text) {
    return text.find_first_not_of(" \t\r\n") == std::string_view::npos;
}

std::string_view text_of(bq::doc const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

// `expected` is the JSON Native read of `in.json` and `types` its JSON Interop read, which tells
// string scalars from the others. Returns the path of the first difference, or nothing.
std::optional<std::string> first_difference(bq::doc const& expected, bq::doc const& types,
                                            bq::doc const& actual, std::string const& path) {
    if (bq::annotation::kind(types) == bq::annotation::node_kind::scalar) {
        if (!actual.children().empty()) {
            return path + ": a container, not a scalar";
        }
        if (bq::annotation::qualifier(types).empty() && text_of(actual) != text_of(expected)) {
            return path + ": \"" + std::string(text_of(actual)) + "\", not \"" +
                   std::string(text_of(expected)) + '"';
        }
        return std::nullopt;
    }
    if (actual.children().size() != expected.children().size()) {
        return path + ": " + std::to_string(actual.children().size()) + " children, not " +
               std::to_string(expected.children().size());
    }
    auto actual_entry = actual.children().begin();
    auto type_entry = types.children().begin();
    bool const is_mapping = bq::annotation::kind(types) == bq::annotation::node_kind::mapping;
    for (auto const& [key, child] : expected.children()) {
        // JSON object members have no order, and `in.json` does not always keep the YAML order.
        auto const actual_child = is_mapping ? actual.children().find(key) : actual_entry++;
        auto const type_child =
            is_mapping ? types.children().find(bq::annotation::escaped(key)) : type_entry++;
        if (actual_child == actual.children().end() || actual_child->first != key) {
            return path + ": no Key \"" + std::string(key) + '"';
        }
        if (auto difference = first_difference(child, type_child->second, actual_child->second,
                                               path + '/' + key)) {
            return difference;
        }
    }
    return std::nullopt;
}

} // namespace

BOOST_AUTO_TEST_SUITE(yaml_corpus)

BOOST_AUTO_TEST_CASE(error_cases_fail_in_both_profiles) {
    auto const cases = test_cases();
    BOOST_TEST_REQUIRE(cases.size() == 402u, "dep/yaml-test-suite must be on the data branch");
    std::size_t checked = 0;
    for (auto const& test : cases) {
        if (!test.has("error") || skipped_cases.contains(test.id)) {
            continue;
        }
        ++checked;
        BOOST_TEST_CHECKPOINT(test.id);
        auto const text = contents(test.folder / "in.yaml");
        BOOST_TEST(!read(text, bq::profile::native).has_value(), test.id << " Native");
        BOOST_TEST(!read(text, bq::profile::interop).has_value(), test.id << " Interop");
    }
    BOOST_TEST(checked == 91u);
}

// A read may fail with a code whose condition is `unsupported` (complex Keys, multiple documents,
// encodings) without a skip-list entry.
BOOST_AUTO_TEST_CASE(valid_cases_read_in_both_profiles_or_are_unsupported) {
    auto const cases = test_cases();
    BOOST_TEST_REQUIRE(cases.size() == 402u, "dep/yaml-test-suite must be on the data branch");
    std::size_t checked = 0;
    for (auto const& test : cases) {
        if (test.has("error") || skipped_cases.contains(test.id)) {
            continue;
        }
        ++checked;
        BOOST_TEST_CHECKPOINT(test.id);
        auto const text = contents(test.folder / "in.yaml");
        auto const native = read(text, bq::profile::native);
        auto const interop = read(text, bq::profile::interop);
        BOOST_TEST((native.has_value() || is_unsupported(native)), test.id << " Native");
        BOOST_TEST((interop.has_value() || is_unsupported(interop)), test.id << " Interop");
    }
    BOOST_TEST(checked == 301u);
}

// `in.json` holds one JSON value per document: it is blank for a test with no document, and a test
// with several fails `unsupported`. Native Forms do not occur in these files.
BOOST_AUTO_TEST_CASE(single_document_cases_match_their_json) {
    auto const cases = test_cases();
    BOOST_TEST_REQUIRE(cases.size() == 402u, "dep/yaml-test-suite must be on the data branch");
    std::size_t checked = 0;
    for (auto const& test : cases) {
        if (test.has("error") || !test.has("in.json") || skipped_cases.contains(test.id)) {
            continue;
        }
        auto const json = contents(test.folder / "in.json");
        auto const actual = read(contents(test.folder / "in.yaml"), bq::profile::native);
        if (is_unsupported(actual) || is_blank(json)) {
            continue;
        }
        ++checked;
        BOOST_TEST_CHECKPOINT(test.id);
        auto const expected = bq::json.read<bq::doc>(json, bq::profile::native);
        auto const types = bq::json.read<bq::doc>(json, bq::profile::interop);
        if (!actual.has_value() || !expected.has_value() || !types.has_value()) {
            BOOST_TEST(actual.has_value(), test.id << " YAML");
            BOOST_TEST((expected.has_value() && types.has_value()), test.id << " in.json");
            continue;
        }
        auto const difference = first_difference(*expected, *types, *actual, test.id);
        BOOST_TEST(!difference.has_value(), difference.value_or(""));
    }
    BOOST_TEST(checked == 240u);
}

BOOST_AUTO_TEST_SUITE_END()
