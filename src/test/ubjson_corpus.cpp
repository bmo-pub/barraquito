#include <bq/doc.hpp>
#include <bq/format/json.hpp>
#include <bq/format/ubjson.hpp>

#include "ubjson_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

// nlohmann/json_test_data, https://github.com/nlohmann/json_test_data, tag v3.2.0. The repository
// has no license file, so no file content is copied into inline tests. Each `<name>.json.ubjson`
// is the UBJSON form of the `<name>.json` file next to it.
std::filesystem::path const corpus_root = BQ_CORPUS_JSON_TEST_DATA;

constexpr std::size_t corpus_files = 42;

// `json_testsuite/sample.json` nests deeper than the default limit; `all_unicode.json` has more
// than 1 Mi Entries, the JSON default.
constexpr bq::format::ubjson::read_options corpus_options{.max_depth = 1000};
constexpr bq::format::json::read_options json_twin_options{.max_depth = 1000,
                                                           .max_entries = 4194304};

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// Paths relative to the corpus root, sorted.
std::vector<std::string> ubjson_files() {
    std::vector<std::string> names;
    for (auto const& entry : std::filesystem::recursive_directory_iterator(corpus_root)) {
        if (entry.is_regular_file() && entry.path().extension() == ".ubjson") {
            names.push_back(entry.path().lexically_relative(corpus_root).generic_string());
        }
    }
    std::ranges::sort(names);
    return names;
}

using name_set = std::set<std::string, std::less<>>;

// Files whose bytes no `optimization` style gives back; they take `read(write(read(x))) ==
// read(x)`.
name_set const second_path = {};

// Files that are not checked, with their reasons.
name_set const skipped = {};

std::optional<bq::format::ubjson::optimization> byte_exact_style(std::string_view data,
                                                                 bq::doc const& tree) {
    auto const expected = std::as_bytes(std::span(data));
    for (auto const style :
         {bq::format::ubjson::optimization::count, bq::format::ubjson::optimization::none}) {
        auto const written = bq::test::ubjson::write_bytes<bq::profile::interop_t>(tree, style);
        if (written && std::ranges::equal(*written, expected)) {
            return style;
        }
    }
    return std::nullopt;
}

std::optional<bq::format::ubjson::optimization> check_interop(std::string const& name,
                                                              std::string_view data) {
    auto const read = bq::test::ubjson::interop_read<bq::doc>(data, corpus_options);
    BOOST_TEST_REQUIRE(read.has_value());
    auto const style = byte_exact_style(data, *read);
    BOOST_TEST(style.has_value() != second_path.contains(name),
               (style ? "byte-exact, but listed in second_path" : "not byte-exact"));
    for (auto const optimization :
         {bq::format::ubjson::optimization::count, bq::format::ubjson::optimization::none}) {
        auto const written =
            bq::test::ubjson::write_bytes<bq::profile::interop_t>(*read, optimization);
        BOOST_TEST_REQUIRE(written.has_value());
        auto const reread = bq::test::ubjson::interop_read<bq::doc>(
            bq::test::binary::text_of(*written), corpus_options);
        BOOST_TEST((reread.has_value() && *reread == *read));
    }
    return style;
}

void check_json_equivalence(std::filesystem::path const& path, std::string_view data) {
    auto const ubjson = bq::test::ubjson::read<bq::doc>(data, corpus_options);
    BOOST_TEST_REQUIRE(ubjson.has_value());
    auto const json_path = std::filesystem::path(path).replace_extension();
    auto const json = bq::json.read<bq::doc>(contents(json_path), json_twin_options);
    BOOST_TEST_REQUIRE(json.has_value(), json_path.string());
    BOOST_TEST(bq::test::binary::equal_up_to_numbers(*ubjson, *json));
}

template <class Check>
void for_each_file(Check check) {
    auto const names = ubjson_files();
    BOOST_TEST_REQUIRE(names.size() == corpus_files, "dep/json_test_data must be at v3.2.0");
    std::size_t skips_found = 0;
    for (auto const& name : names) {
        if (skipped.contains(name)) {
            ++skips_found;
            continue;
        }
        BOOST_TEST_CONTEXT(name) {
            check(name, corpus_root / name);
        }
    }
    BOOST_TEST(skips_found == skipped.size(), "every skipped file must be found");
}

} // namespace

BOOST_AUTO_TEST_SUITE(ubjson_corpus)

BOOST_AUTO_TEST_CASE(interop_writes_every_file_back_byte_for_byte_or_to_the_same_document) {
    std::size_t second_path_found = 0;
    std::size_t byte_exact_without_optimization = 0;
    for_each_file([&](std::string const& name, std::filesystem::path const& path) {
        second_path_found += second_path.contains(name) ? 1 : 0;
        auto const style = check_interop(name, contents(path));
        byte_exact_without_optimization += style == bq::format::ubjson::optimization::none ? 1 : 0;
    });
    BOOST_TEST(second_path_found == second_path.size(), "every second-path file must be found");
    BOOST_TEST(byte_exact_without_optimization == corpus_files - second_path.size());
}

BOOST_AUTO_TEST_CASE(native_reads_every_file_to_the_document_of_its_json_twin) {
    for_each_file([](std::string const&, std::filesystem::path const& path) {
        check_json_equivalence(path, contents(path));
    });
}

BOOST_AUTO_TEST_SUITE_END()
