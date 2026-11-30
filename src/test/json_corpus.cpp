#include <bq/doc.hpp>
#include <bq/format/json.hpp>

#include "json_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace {

[[maybe_unused]] std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The parser and the Tree recurse once per level, so code that reads untrusted input must limit
// depth (doc/tree.md). Without a limit, n_structure_open_array_object.json (50000 levels)
// overflows the stack of an ASan debug build. The deepest case that must read has 500 levels.
constexpr bq::format::json::read_options corpus_options{.max_depth = 1000};

[[maybe_unused]] bool reads(std::filesystem::path const& file) {
    return bq::test::read<bq::doc>(contents(file), corpus_options).has_value();
}

} // namespace

BOOST_AUTO_TEST_SUITE(json_corpus)

#ifdef BQ_CORPUS_JSON_TEST_SUITE
std::vector<std::filesystem::path> test_suite_files(std::string_view prefix) {
    std::vector<std::filesystem::path> files;
    for (auto const& entry : std::filesystem::directory_iterator(BQ_CORPUS_JSON_TEST_SUITE)) {
        if (entry.path().filename().string().starts_with(prefix)) {
            files.push_back(entry.path());
        }
    }
    std::ranges::sort(files);
    return files;
}

BOOST_AUTO_TEST_CASE(json_test_suite_y_cases_read) {
    auto const files = test_suite_files("y_");
    BOOST_TEST_REQUIRE(files.size() == 95u);
    for (auto const& file : files) {
        BOOST_TEST(reads(file), file.filename());
    }
}

// The reader always reads JSON5 (ADR 0013). Rules from JSON5 1.0.0, https://spec.json5.org/.
// Bytes that are not well-formed UTF-8 are stored as they are: the reader does not validate
// UTF-8 (ADR 0013); JSONTestSuite rates that as `i_`.
std::set<std::string, std::less<>> const n_cases_that_json5_accepts = {
    "n_array_extra_comma.json",                    // 4 Arrays: trailing comma
    "n_array_number_and_comma.json",               // 4 Arrays: trailing comma
    "n_number_+1.json",                            // 6 Numbers: leading plus sign
    "n_number_-2..json",                           // 6 Numbers: trailing decimal point
    "n_number_-NaN.json",                          // 6 Numbers: NaN, with sign
    "n_number_.2e-3.json",                         // 6 Numbers: leading decimal point
    "n_number_0.e1.json",                          // 6 Numbers: trailing decimal point
    "n_number_2.e+3.json",                         // 6 Numbers: trailing decimal point
    "n_number_2.e-3.json",                         // 6 Numbers: trailing decimal point
    "n_number_2.e3.json",                          // 6 Numbers: trailing decimal point
    "n_number_NaN.json",                           // 6 Numbers: NaN
    "n_number_hex_1_digit.json",                   // 6 Numbers: hexadecimal
    "n_number_hex_2_digits.json",                  // 6 Numbers: hexadecimal
    "n_number_infinity.json",                      // 6 Numbers: Infinity
    "n_number_minus_infinity.json",                // 6 Numbers: Infinity, with sign
    "n_number_neg_real_without_int_part.json",     // 6 Numbers: leading decimal point
    "n_number_real_without_fractional_part.json",  // 6 Numbers: trailing decimal point
    "n_number_starting_with_dot.json",             // 6 Numbers: leading decimal point
    "n_object_key_with_single_quotes.json",        // 3 Objects: identifier name; 5 single quotes
    "n_object_lone_continuation_byte_in_key_and_trailing_comma.json", // 3 Objects: trailing comma
    "n_object_repeated_null_null.json",            // 3 Objects: identifier name (reserved word)
    "n_object_single_quote.json",                  // 3 Objects: single-quoted name
    "n_object_trailing_comma.json",                // 3 Objects: trailing comma
    "n_object_trailing_comment.json",              // 7 Comments: multi-line comment
    "n_object_trailing_comment_slash_open.json",   // 7 Comments: single-line comment to the end
    "n_object_unquoted_key.json",                  // 3 Objects: identifier name
    "n_string_backslash_00.json",                  // 5.1 Escapes: any other character (NUL)
    "n_string_escape_x.json",                      // 5.1 Escapes: \xHH
    "n_string_escaped_ctrl_char_tab.json",         // 5.1 Escapes: any other character (tab)
    "n_string_escaped_emoji.json",                 // 5.1 Escapes: any other character
    "n_string_invalid_backslash_esc.json",         // 5.1 Escapes: any other character (\a)
    "n_string_invalid_utf8_after_escape.json",     // 5.1 Escapes: any other character
    "n_string_single_quote.json",                  // 5 Strings: single quotes
    "n_string_unescaped_ctrl_char.json",           // 5 Strings: raw control character (NUL)
    "n_string_unescaped_tab.json",                 // 5 Strings: raw control character (tab)
    "n_string_unicode_CapitalU.json",              // 5.1 Escapes: any other character (\U)
    "n_structure_object_with_comment.json",        // 7 Comments: multi-line comment
    "n_structure_whitespace_formfeed.json",        // 8 White Space: form feed
};

BOOST_AUTO_TEST_CASE(json_test_suite_n_cases_fail_unless_json5_accepts_them) {
    auto const files = test_suite_files("n_");
    BOOST_TEST_REQUIRE(files.size() == 188u);
    std::size_t accepted = 0;
    for (auto const& file : files) {
        auto const name = file.filename().string();
        if (n_cases_that_json5_accepts.contains(name)) {
            ++accepted;
            BOOST_TEST(reads(file), name);
        } else {
            BOOST_TEST(!reads(file), name);
        }
    }
    BOOST_TEST(accepted == n_cases_that_json5_accepts.size());
}

BOOST_AUTO_TEST_CASE(json_test_suite_i_cases_finish) {
    auto const files = test_suite_files("i_");
    BOOST_TEST_REQUIRE(files.size() == 35u);
    for (auto const& file : files) {
        BOOST_TEST_CHECKPOINT(file.filename());
        static_cast<void>(reads(file));
    }
}
#endif

#ifdef BQ_CORPUS_JSON5_TESTS
// json5-tests naming rule: `.json` and `.json5` files are valid, `.js` and `.txt` files are not.
// `todo/` holds cases the suite has not decided yet.
BOOST_AUTO_TEST_CASE(json5_tests_valid_files_read_and_invalid_files_fail) {
    std::size_t valid = 0;
    std::size_t invalid = 0;
    std::filesystem::path const root = BQ_CORPUS_JSON5_TESTS;
    for (auto const& folder : std::filesystem::directory_iterator(root)) {
        auto const folder_name = folder.path().filename().string();
        if (!folder.is_directory() || folder_name.starts_with('.') || folder_name == "todo") {
            continue;
        }
        for (auto const& entry : std::filesystem::directory_iterator(folder.path())) {
            auto const extension = entry.path().extension();
            auto const name = folder_name + '/' + entry.path().filename().string();
            if (extension == ".json" || extension == ".json5") {
                ++valid;
                BOOST_TEST(reads(entry.path()), name);
            } else if (extension == ".js" || extension == ".txt") {
                ++invalid;
                BOOST_TEST(!reads(entry.path()), name);
            }
        }
    }
    BOOST_TEST(valid == 81u);
    BOOST_TEST(invalid == 31u);
}
#endif

BOOST_AUTO_TEST_SUITE_END()
