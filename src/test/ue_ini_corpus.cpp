#include <bq/doc.hpp>
#include <bq/format/ue_ini/read.hpp>
#include <bq/format/ue_ini/write.hpp>

#include "ue_ini_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <bit>
#include <cstddef>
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

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::ue_ini::utf16;

// Unreal Engine 5.8.0 `Engine/Config`, Unreal Engine EULA. No engine text is copied into the tree.
std::filesystem::path const config_root = BQ_CORPUS_UNREAL_ENGINE_CONFIG;

using skip_list = std::map<std::string, std::string_view, std::less<>>;

// Files that this Format cannot read, write or round-trip, by path relative to `Engine/Config`,
// each with its reason.
skip_list const skipped = {};

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct config_file {
    std::string name;
    std::string text;
};

std::vector<config_file> config_files() {
    std::vector<config_file> files;
    for (auto const& entry : std::filesystem::recursive_directory_iterator(config_root)) {
        if (entry.is_regular_file() && entry.path().extension() == ".ini") {
            files.push_back({entry.path().lexically_relative(config_root).generic_string(),
                             contents(entry.path())});
        }
    }
    std::ranges::sort(files, {}, &config_file::name);
    return files;
}

std::vector<config_file> checked_files() {
    std::vector<config_file> checked;
    std::size_t skipped_count = 0;
    for (auto& file : config_files()) {
        if (skipped.contains(file.name)) {
            ++skipped_count;
        } else {
            checked.push_back(std::move(file));
        }
    }
    BOOST_TEST_REQUIRE(!checked.empty(), "dep/UnrealEngine/Engine/Config has no .ini files");
    BOOST_TEST(skipped_count == skipped.size(), "every skipped file must exist");
    return checked;
}

std::string with_lf(std::string_view text) {
    std::string result;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (!text.substr(at).starts_with("\r\n")) {
            result += text[at];
        }
    }
    return result;
}

std::optional<bq::doc> read(std::string const& name, std::string_view text) {
    auto result = bq::ue_ini::read(text);
    if (!result) {
        BOOST_TEST(result.has_value(), name << ": " << result.error().code.message() << " at "
                                            << result.error().line << ':' << result.error().column);
        return std::nullopt;
    }
    return std::move(*result);
}

std::optional<std::string> write(std::string const& name, bq::doc const& document) {
    auto result = bq::test::ue_ini::write_text(document);
    if (!result) {
        BOOST_TEST(result.has_value(), name << ": " << result.error().code.message() << " at "
                                            << result.error().offset);
        return std::nullopt;
    }
    return std::move(*result);
}

std::string_view text_of(bq::doc const& tree) {
    return {reinterpret_cast<char const*>(tree.payload().data()), tree.payload().size()};
}

std::optional<std::string> first_difference(bq::doc const& expected, bq::doc const& actual) {
    if (text_of(actual) != text_of(expected)) {
        return "Payload \"" + std::string(text_of(actual)) + "\", not \"" +
               std::string(text_of(expected)) + '"';
    }
    auto actual_entry = actual.children().begin();
    for (auto const& [key, child] : expected.children()) {
        if (actual_entry == actual.children().end()) {
            return "no Entry \"" + std::string(key) + '"';
        }
        if (actual_entry->first != key) {
            return "Key \"" + std::string(actual_entry->first) + "\", not \"" + std::string(key) +
                   '"';
        }
        if (auto difference = first_difference(child, actual_entry->second)) {
            return std::string(key) + '/' + *difference;
        }
        ++actual_entry;
    }
    if (actual_entry != actual.children().end()) {
        return "extra Entry \"" + std::string(actual_entry->first) + '"';
    }
    return std::nullopt;
}

void check_same(std::string const& what, bq::doc const& expected, bq::doc const& actual) {
    auto const difference = first_difference(expected, actual);
    BOOST_TEST(!difference.has_value(), what << ": " << difference.value_or(""));
}

std::size_t lines_with_key(bq::doc const& section, std::string_view key) {
    return static_cast<std::size_t>(std::ranges::count_if(
        section.children(), [&](auto const& entry) { return entry.first == key; }));
}

template <class Predicate>
bool any_line_key(bq::doc const& document, Predicate predicate) {
    return std::ranges::any_of(document.children(), [&](auto const& section) {
        return std::ranges::any_of(section.second.children(),
                                   [&](auto const& entry) { return predicate(entry.first); });
    });
}

} // namespace

BOOST_AUTO_TEST_SUITE(ue_ini_corpus)

BOOST_AUTO_TEST_CASE(every_file_round_trips) {
    for (auto const& file : checked_files()) {
        BOOST_TEST_CHECKPOINT(file.name);
        auto const document = read(file.name, file.text);
        if (!document) {
            continue;
        }
        auto const written = write(file.name, *document);
        if (!written) {
            continue;
        }
        auto const reread = read(file.name + " (written)", *written);
        if (!reread) {
            continue;
        }
        check_same(file.name + ": write then read", *document, *reread);
        auto const rewritten = write(file.name + " (written)", *reread);
        BOOST_TEST((rewritten == written), file.name << ": write, read and write changes the text");
    }
}

BOOST_AUTO_TEST_CASE(every_encoding_variant_reads_as_the_file) {
    for (auto const& file : checked_files()) {
        BOOST_TEST_CHECKPOINT(file.name);
        auto const document = read(file.name, file.text);
        if (!document) {
            continue;
        }
        auto const variants = {
            std::pair{" with LF"s, with_lf(file.text)},
            std::pair{" with a UTF-8 BOM"s, "\xEF\xBB\xBF"s + file.text},
            std::pair{" as UTF-16LE"s, utf16(file.text, std::endian::little)},
            std::pair{" as UTF-16BE"s, utf16(file.text, std::endian::big)},
        };
        for (auto const& [suffix, text] : variants) {
            if (auto const variant = read(file.name + suffix, text)) {
                check_same(file.name + suffix, *document, *variant);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(base_engine_has_the_core_redirects) {
    auto const path = config_root / "BaseEngine.ini";
    BOOST_TEST_REQUIRE(std::filesystem::is_regular_file(path),
                       "BaseEngine.ini is missing: the corpus is incomplete");
    auto const document = read("BaseEngine.ini", contents(path));
    BOOST_TEST_REQUIRE(document.has_value());
    BOOST_TEST(document->children().size() > 12u);
    auto const redirects = document->children().find("CoreRedirects"sv);
    BOOST_TEST_REQUIRE((redirects != document->children().end()));
    for (auto const key : {"+ClassRedirects"sv, "+PackageRedirects"sv, "+StructRedirects"sv,
                           "+EnumRedirects"sv, "+FunctionRedirects"sv, "+PropertyRedirects"sv}) {
        BOOST_TEST(lines_with_key(redirects->second, key) > 10u, key);
    }
    BOOST_TEST(std::ranges::none_of(redirects->second.children(), [](auto const& entry) {
        return entry.first.starts_with(';');
    }));
}

BOOST_AUTO_TEST_CASE(keys_keep_their_operators_and_drop_comments) {
    std::vector<bq::doc> documents;
    for (auto const& file : checked_files()) {
        if (auto document = read(file.name, file.text)) {
            BOOST_TEST(!any_line_key(*document,
                                     [](std::string_view key) {
                                         return key.starts_with(';') ||
                                                key.find_first_of("\r\n") != key.npos;
                                     }),
                       file.name);
            documents.push_back(std::move(*document));
        }
    }
    for (char const prefix : {'+', '.', '!', '@'}) {
        BOOST_TEST(std::ranges::any_of(documents,
                                       [&](bq::doc const& document) {
                                           return any_line_key(document, [&](std::string_view key) {
                                               return key.starts_with(prefix);
                                           });
                                       }),
                   "no Key starts with " << prefix);
    }
}

BOOST_AUTO_TEST_SUITE_END()
