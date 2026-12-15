#include <bq/detail/parse_number.hpp>
#include <bq/doc.hpp>
#include <bq/format/annotation.hpp>
#include <bq/format/json.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml.hpp>

#include "toml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

using namespace std::string_view_literals;

constexpr auto interop = bq::profile::interop;

// toml-test, https://github.com/toml-lang/toml-test. MIT License. Copyright (c) 2018 TOML authors.
// `tests/files-toml-1.1.0` lists the cases, relative to `tests/`. The list and the `.json` files
// can have CRLF line ends; the `.toml` files are exact.
std::filesystem::path const tests_root = std::filesystem::path(BQ_CORPUS_TOML_TEST) / "tests";

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::vector<std::string> listed_files() {
    std::vector<std::string> files;
    std::ifstream list(tests_root / "files-toml-1.1.0", std::ios::binary);
    for (std::string line; std::getline(list, line);) {
        if (line.ends_with('\r')) {
            line.pop_back();
        }
        if (!line.empty()) {
            files.push_back(line);
        }
    }
    return files;
}

constexpr std::size_t listed_invalid_cases = 502;
constexpr std::size_t listed_valid_cases = 218;

using skip_list = std::map<std::string, std::string_view, std::less<>>;

// Cases whose expected result this reader cannot meet, by path, each with its reason.
skip_list const read_skipped = {};

constexpr std::string_view time_gains_seconds = "the writer adds `:00` to a time without seconds";
constexpr std::string_view section_falls_back =
    "a section followed by Key-value pairs of its parent table is written in the Native layout";
constexpr std::string_view dotted_falls_back =
    "a dotted table with a section Child is written as a section";

// Cases whose Document differs on purpose after a write and a read, each with its reason.
skip_list const round_trip_skipped = {
    {"valid/datetime/no-seconds.toml", time_gains_seconds},
    {"valid/spec-1.1.0/common-29.toml", time_gains_seconds},
    {"valid/spec-1.1.0/common-31.toml", time_gains_seconds},
    {"valid/spec-1.1.0/common-34.toml", time_gains_seconds},
    {"valid/array/open-parent-table.toml", section_falls_back},
    {"valid/implicit-and-explicit-after.toml", section_falls_back},
    {"valid/table/array-implicit-and-explicit-after.toml", section_falls_back},
    {"valid/table/without-super-with-values.toml", section_falls_back},
    {"valid/spec-1.1.0/common-46.toml", dotted_falls_back},
    {"valid/table/array-within-dotted.toml", dotted_falls_back},
};

// The listed `.toml` cases in `folder` that `skipped` does not name. Every skipped case in
// `folder` must be listed, so that the count stays exact.
std::vector<std::string> checked_cases(std::string_view folder, std::size_t listed_count,
                                       skip_list const& skipped) {
    std::vector<std::string> listed;
    for (auto const& file : listed_files()) {
        if (file.starts_with(folder) && file.ends_with(".toml")) {
            listed.push_back(file);
        }
    }
    BOOST_TEST_REQUIRE(listed.size() == listed_count, "dep/toml-test must be at 96fd088");
    std::vector<std::string> checked;
    std::ranges::copy_if(listed, std::back_inserter(checked),
                         [&](auto const& file) { return !skipped.contains(file); });
    auto const skipped_in_folder = std::ranges::count_if(
        skipped, [&](auto const& skip) { return skip.first.starts_with(folder); });
    BOOST_TEST(listed.size() - checked.size() == static_cast<std::size_t>(skipped_in_folder),
               "every skipped case must be listed");
    return checked;
}

// The parser and the Tree recurse once per level (doc/reference/api/tree.md).
constexpr bq::format::toml::read_options corpus_options{.max_depth = 1000};

std::expected<bq::doc, bq::format::toml::read_error> read(std::string_view text) {
    return bq::toml.read<bq::doc>(text, interop, corpus_options);
}

std::string_view text_of(bq::doc const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

void assign_text(bq::doc& tree, std::string_view text) {
    tree.payload().assign_range(std::as_bytes(std::span(text)));
}

std::string_view interop_type(std::string_view tagged_type) {
    if (tagged_type == "integer") {
        return "int";
    }
    if (tagged_type == "datetime" || tagged_type == "datetime-local") {
        return "datetime";
    }
    if (tagged_type == "date-local") {
        return "date";
    }
    if (tagged_type == "time-local") {
        return "time";
    }
    return tagged_type;
}

bool is_tagged_scalar(bq::doc const& json) {
    if (bq::annotation::kind(json) != bq::annotation::node_kind::mapping ||
        json.children().size() != 2) {
        return false;
    }
    auto const type = json.children().find("type"sv);
    auto const value = json.children().find("value"sv);
    return type != json.children().end() && value != json.children().end() &&
           bq::annotation::kind(type->second) == bq::annotation::node_kind::scalar &&
           bq::annotation::kind(value->second) == bq::annotation::node_kind::scalar &&
           bq::annotation::qualifier(type->second).empty() &&
           bq::annotation::qualifier(value->second).empty();
}

// Tagged JSON (`{"type": …, "value": …}`), read with the JSON Interop Profile, to the Interop
// Document the TOML reader gives. The JSON reader already escapes Keys and strings.
bq::doc expected_document(bq::doc const& json) {
    bq::doc expected;
    if (is_tagged_scalar(json)) {
        auto const type = text_of(json.children().find("type"sv)->second);
        auto const value = text_of(json.children().find("value"sv)->second);
        if (type == "string") {
            assign_text(expected, value);
        } else {
            assign_text(expected, bq::annotation::unescaped(value));
            assign_text(expected.children().emplace_back("$bq:t"sv).second, interop_type(type));
        }
        return expected;
    }
    bool const is_sequence = bq::annotation::kind(json) == bq::annotation::node_kind::sequence;
    assign_text(expected, is_sequence ? "$bq:[]"sv : "$bq:{}"sv);
    for (auto const& [key, child] : json.children()) {
        expected.children().emplace_back(key, expected_document(child));
    }
    return expected;
}

std::string without_underscores(std::string_view token) {
    std::string digits;
    std::ranges::copy_if(token, std::back_inserter(digits), [](char c) { return c != '_'; });
    return digits;
}

std::optional<std::int64_t> integer_value(std::string_view token) {
    auto digits = without_underscores(token);
    std::string_view text = digits;
    bool const negative = text.starts_with('-');
    if (text.starts_with('-') || text.starts_with('+')) {
        text.remove_prefix(1);
    }
    int base = 10;
    if (text.starts_with("0x")) {
        base = 16;
    } else if (text.starts_with("0o")) {
        base = 8;
    } else if (text.starts_with("0b")) {
        base = 2;
    }
    if (base != 10) {
        text.remove_prefix(2);
    }
    std::uint64_t magnitude = 0;
    auto const [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), magnitude, base);
    if (error != std::errc() || end != text.data() + text.size()) {
        return std::nullopt;
    }
    if (negative) {
        return static_cast<std::int64_t>(0 - magnitude);
    }
    return static_cast<std::int64_t>(magnitude);
}

std::optional<double> float_value(std::string_view token) {
    auto digits = without_underscores(token);
    std::string_view text = digits;
    bool const negative = text.starts_with('-');
    if (text.starts_with('-') || text.starts_with('+')) {
        text.remove_prefix(1);
    }
    double value = 0;
    if (text == "inf") {
        value = HUGE_VAL;
    } else if (text == "nan") {
        value = NAN;
    } else if (bq::detail::parse_number(text, value) != std::errc{}) {
        return std::nullopt;
    }
    return negative ? -value : value;
}

bool same_float(std::string_view actual, std::string_view expected) {
    auto const a = float_value(actual);
    auto const e = float_value(expected);
    if (!a || !e) {
        return false;
    }
    if (std::isnan(*a) || std::isnan(*e)) {
        return std::isnan(*a) && std::isnan(*e);
    }
    return *a == *e;
}

// The fields of a date, time or date-time token. An offset date-time compares as an instant; the
// local forms compare field by field. Missing seconds are zero; trailing fraction zeros are
// dropped.
struct date_time {
    std::optional<std::int64_t> days;
    std::optional<std::int64_t> seconds;
    std::string fraction;
    std::optional<std::int64_t> offset_minutes;

    bool operator==(date_time const&) const = default;
};

std::int64_t days_from_civil(std::int64_t year, std::int64_t month, std::int64_t day) {
    year -= month <= 2;
    std::int64_t const era = (year >= 0 ? year : year - 399) / 400;
    std::int64_t const year_of_era = year - era * 400;
    std::int64_t const day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    std::int64_t const day_of_era =
        year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + day_of_era - 719468;
}

std::int64_t number(std::string_view text, std::size_t at, std::size_t size) {
    std::int64_t value = 0;
    std::from_chars(text.data() + at, text.data() + at + size, value);
    return value;
}

std::optional<date_time> date_time_value(std::string_view token) {
    date_time result;
    std::string_view rest = token;
    if (rest.size() >= 10 && rest[4] == '-') {
        result.days = days_from_civil(number(rest, 0, 4), number(rest, 5, 2), number(rest, 8, 2));
        rest.remove_prefix(10);
        if (rest.empty()) {
            return result;
        }
        rest.remove_prefix(1);
    }
    if (rest.size() < 5 || rest[2] != ':') {
        return std::nullopt;
    }
    std::int64_t seconds = number(rest, 0, 2) * 3600 + number(rest, 3, 2) * 60;
    rest.remove_prefix(5);
    if (rest.starts_with(':')) {
        seconds += number(rest, 1, 2);
        rest.remove_prefix(3);
    }
    if (rest.starts_with('.')) {
        auto const end = std::min(rest.find_first_not_of("0123456789", 1), rest.size());
        result.fraction = rest.substr(1, end - 1);
        rest.remove_prefix(end);
        while (result.fraction.ends_with('0')) {
            result.fraction.pop_back();
        }
    }
    result.seconds = seconds;
    if (rest == "Z" || rest == "z") {
        result.offset_minutes = 0;
    } else if (rest.size() == 6 && (rest[0] == '+' || rest[0] == '-')) {
        auto const minutes = number(rest, 1, 2) * 60 + number(rest, 4, 2);
        result.offset_minutes = rest[0] == '-' ? -minutes : minutes;
    } else if (!rest.empty()) {
        return std::nullopt;
    }
    if (result.offset_minutes && result.days) {
        auto const instant = *result.days * 86400 + *result.seconds - *result.offset_minutes * 60;
        return date_time{{}, instant, result.fraction, 0};
    }
    return result;
}

bool same_value(std::string_view type, std::string_view actual, std::string_view expected) {
    if (type == "int") {
        auto const value = integer_value(actual);
        return value && value == integer_value(expected);
    }
    if (type == "float") {
        return same_float(actual, expected);
    }
    if (type == "datetime" || type == "date" || type == "time") {
        auto const value = date_time_value(actual);
        return value && value == date_time_value(expected);
    }
    return actual == expected;
}

bq::annotation::node_kind kind_of(bq::doc const& tree, bool is_root) {
    return is_root ? bq::annotation::node_kind::mapping : bq::annotation::kind(tree);
}

// Ignores Container Descriptors and mapping Key order; compares values as toml-test does.
// Returns the path of the first difference, or nothing.
std::optional<std::string> first_difference(bq::doc const& expected, bq::doc const& actual,
                                            std::string const& path, bool is_root = false) {
    auto const kind = kind_of(expected, is_root);
    if (kind_of(actual, is_root) != kind) {
        return path + ": another kind";
    }
    if (kind == bq::annotation::node_kind::scalar) {
        auto const type = bq::annotation::qualifier(expected);
        if (bq::annotation::qualifier(actual) != type) {
            return path + ": type \"" + std::string(bq::annotation::qualifier(actual)) +
                   "\", not \"" + std::string(type) + '"';
        }
        if (!same_value(type, text_of(actual), text_of(expected))) {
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
    for (auto const& [key, child] : expected.children()) {
        auto const actual_child = kind == bq::annotation::node_kind::mapping
                                      ? actual.children().find(std::string_view(key))
                                      : actual_entry++;
        if (actual_child == actual.children().end()) {
            return path + ": no Key \"" + key + '"';
        }
        if (auto difference = first_difference(child, actual_child->second, path + '/' + key)) {
            return difference;
        }
    }
    return std::nullopt;
}

} // namespace

BOOST_AUTO_TEST_SUITE(toml_corpus)

BOOST_AUTO_TEST_CASE(invalid_cases_fail) {
    for (auto const& test : checked_cases("invalid/", listed_invalid_cases, read_skipped)) {
        BOOST_TEST_CHECKPOINT(test);
        BOOST_TEST(!read(contents(tests_root / test)).has_value(), test);
    }
}

BOOST_AUTO_TEST_CASE(valid_cases_read_as_their_tagged_json) {
    for (auto const& test : checked_cases("valid/", listed_valid_cases, read_skipped)) {
        BOOST_TEST_CHECKPOINT(test);
        auto const json_file = (tests_root / test).replace_extension(".json");
        auto const json = bq::json.read<bq::doc>(contents(json_file), interop);
        BOOST_TEST_REQUIRE(json.has_value(), json_file);
        auto const actual = read(contents(tests_root / test));
        if (!actual.has_value()) {
            BOOST_TEST(actual.has_value(), test << ": " << actual.error().code.message() << " at "
                                                << actual.error().line << ':'
                                                << actual.error().column);
            continue;
        }
        auto const difference = first_difference(expected_document(*json), *actual, test, true);
        BOOST_TEST(!difference.has_value(), difference.value_or(""));
    }
}

static void round_trip_valid_cases(bq::format::toml::write_options const& options) {
    for (auto const& test : checked_cases("valid/", listed_valid_cases, round_trip_skipped)) {
        BOOST_TEST_CHECKPOINT(test);
        auto const document = read(contents(tests_root / test));
        if (!document.has_value()) {
            continue;
        }
        auto const text = bq::test::toml::write_text(*document, interop, options);
        if (!text.has_value()) {
            BOOST_TEST(text.has_value(), test << ": write fails: " << text.error().code.message());
            continue;
        }
        auto const back = read(*text);
        if (!back.has_value()) {
            BOOST_TEST(back.has_value(),
                       test << ": read of the output fails: " << back.error().code.message()
                            << " at " << back.error().line << ':' << back.error().column << "\n"
                            << *text);
            continue;
        }
        BOOST_TEST((*back == *document), test << ": the Document read back differs\n" << *text);
    }
}

BOOST_AUTO_TEST_CASE(valid_cases_round_trip) {
    round_trip_valid_cases({});
}

BOOST_AUTO_TEST_CASE(valid_cases_round_trip_with_each_write_option) {
    using options = bq::format::toml::write_options;
    round_trip_valid_cases({.line_width = 0});
    round_trip_valid_cases({.line_width = 10});
    round_trip_valid_cases({.base64_line_width = 0, .text_limit = 0});
    round_trip_valid_cases({.indent = 0, .multiline_arrays = true});
    round_trip_valid_cases({.literal_strings = true});
    round_trip_valid_cases({.dotted_tables = true});
    round_trip_valid_cases({.ascii = true});
    round_trip_valid_cases({.compact = true});
    round_trip_valid_cases(options{.line_width = 10,
                                   .indent = 4,
                                   .multiline_arrays = true,
                                   .literal_strings = true,
                                   .dotted_tables = true,
                                   .ascii = true,
                                   .compact = true});
}

BOOST_AUTO_TEST_SUITE_END()
