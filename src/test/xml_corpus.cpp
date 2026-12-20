#include <bq/doc.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml.hpp>

#include "xml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

// W3C XML Conformance Test Suite 20130923, https://www.w3.org/XML/Test/, xmlts20130923.tar.gz
// installed into build/dep/xmlts. Mixed Sun, OASIS, IBM, NIST and Edinburgh copyrights: no corpus
// text is copied into the repository or into inline tests.
std::filesystem::path const suite_root = std::filesystem::path(BQ_CORPUS_XMLTS) / "xmlconf";

// XML 1.0 Fifth Edition, TYPE="valid", ENTITIES="none", OUTPUT in the first canonical form.
constexpr std::size_t selected_tests = 218;

using skip_list = std::map<std::string, std::string_view, std::less<>>;

skip_list const skipped = {};

struct conformance_test {
    std::string id;
    std::filesystem::path input;
    std::filesystem::path output;
};

std::string contents(std::filesystem::path const& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string_view text_of(bq::doc const& tree) {
    auto const& payload = tree.payload();
    return {reinterpret_cast<char const*>(payload.data()), payload.size()};
}

std::optional<std::string_view> attribute(bq::doc const& element, std::string_view name) {
    auto const attributes = element.children().find("@");
    if (attributes == element.children().end()) {
        return std::nullopt;
    }
    auto const value = attributes->second.children().find(name);
    if (value == attributes->second.children().end()) {
        return std::nullopt;
    }
    return text_of(value->second);
}

// The raw text of an Interop element: its Payload and its `#` pieces.
std::string raw_text(bq::doc const& element) {
    std::string text(text_of(element));
    for (auto const& [key, child] : element.children()) {
        if (key == "#") {
            text += text_of(child);
        }
    }
    return text;
}

std::string failure_of(std::expected<bq::doc, bq::format::xml::read_error> const& result) {
    if (result.has_value()) {
        return {};
    }
    auto const& error = result.error();
    return error.code.message() + " at " + std::to_string(error.line) + ":" +
           std::to_string(error.column);
}

bool is_selected(bq::doc const& test) {
    auto const edition = attribute(test, "EDITION");
    auto const version = attribute(test, "VERSION");
    auto const recommendation = attribute(test, "RECOMMENDATION");
    auto const entities = attribute(test, "ENTITIES");
    return attribute(test, "TYPE") == "valid" && attribute(test, "OUTPUT").has_value() &&
           (!entities || *entities == "none") && (!version || *version == "1.0") &&
           (!recommendation || recommendation->starts_with("XML1.0")) &&
           (!edition || edition->contains('5'));
}

void collect_tests(bq::doc const& element, std::filesystem::path const& base,
                   std::vector<conformance_test>& tests) {
    for (auto const& [key, child] : element.children()) {
        if (key == "TEST" && is_selected(child)) {
            auto output = base / std::string(*attribute(child, "OUTPUT"));
            if (!contents(output).starts_with("<!DOCTYPE")) {
                tests.push_back({std::string(*attribute(child, "ID")),
                                 base / std::string(*attribute(child, "URI")), std::move(output)});
            }
        } else if (key != "@") {
            collect_tests(child, base, tests);
        }
    }
}

// A catalog file may hold several TEST elements at its top, so it is read inside a wrapper.
bq::doc read_catalog(std::filesystem::path const& path) {
    std::string text = contents(path);
    if (text.starts_with("<?xml")) {
        text.erase(0, text.find("?>") + 2);
    }
    auto catalog = bq::xml.read("<catalog>" + text + "</catalog>");
    BOOST_TEST_REQUIRE(catalog.has_value(), path.generic_string());
    return std::move(*catalog);
}

// xmlconf.xml names each catalog as an external entity, referenced inside a TESTCASES element
// with its `xml:base`. The Interop read keeps the DOCTYPE and the references as written.
std::vector<conformance_test> selected() {
    auto const suite = bq::xml.read(contents(suite_root / "xmlconf.xml"), bq::profile::interop);
    BOOST_TEST_REQUIRE(suite.has_value());
    std::map<std::string, std::string, std::less<>> catalogs;
    std::string const doctype(text_of(suite->children().find("!DOCTYPE")->second));
    std::regex const entity(R"(<!ENTITY\s+(\S+)\s+SYSTEM\s+"([^"]+)\")");
    for (std::sregex_iterator at(doctype.begin(), doctype.end(), entity), end; at != end; ++at) {
        catalogs.emplace((*at)[1], (*at)[2]);
    }
    std::vector<conformance_test> tests;
    std::regex const reference(R"(&([^;]+);)");
    for (auto const& [key, testcases] : suite->children().find("TESTSUITE")->second.children()) {
        if (key != "TESTCASES") {
            continue;
        }
        auto const base = suite_root / std::string(attribute(testcases, "xml:base").value());
        auto const text = raw_text(testcases);
        for (std::sregex_iterator at(text.begin(), text.end(), reference), end; at != end; ++at) {
            auto const catalog = catalogs.find((*at)[1].str());
            BOOST_TEST_REQUIRE((catalog != catalogs.end()), (*at)[1].str());
            collect_tests(read_catalog(suite_root / catalog->second), base, tests);
        }
    }
    BOOST_TEST_REQUIRE(tests.size() == selected_tests, "xmlts must be xmlts20130923");
    return tests;
}

} // namespace

BOOST_AUTO_TEST_SUITE(xml_corpus)

// The Native read of each input equals the Native read of its canonical OUTPUT, up to the order of
// XML attributes (canonical form sorts them).
BOOST_AUTO_TEST_CASE(each_input_reads_as_its_canonical_output) {
    std::size_t skips_found = 0;
    for (auto const& test : selected()) {
        if (skipped.contains(test.id)) {
            ++skips_found;
            continue;
        }
        BOOST_TEST_CONTEXT(test.id) {
            auto const input = bq::xml.read(contents(test.input));
            BOOST_TEST_REQUIRE(input.has_value(), failure_of(input));
            auto const output = bq::xml.read(contents(test.output));
            BOOST_TEST_REQUIRE(output.has_value(), failure_of(output));
            BOOST_TEST(bq::test::xml::equal_up_to_attribute_order(*input, *output));
        }
    }
    BOOST_TEST(skips_found == skipped.size(), "every skipped test must be found");
}

// `read(write(D)) == D`, `D` the Native read of each input.
BOOST_AUTO_TEST_CASE(each_native_document_reads_back_from_its_written_text) {
    for (auto const& test : selected()) {
        if (skipped.contains(test.id)) {
            continue;
        }
        BOOST_TEST_CONTEXT(test.id) {
            auto const document = bq::xml.read(contents(test.input));
            BOOST_TEST_REQUIRE(document.has_value(), failure_of(document));
            auto const text = bq::test::xml::write_text(*document);
            BOOST_TEST_REQUIRE(text.has_value());
            auto const reread = bq::xml.read(*text);
            BOOST_TEST_REQUIRE(reread.has_value(), failure_of(reread));
            BOOST_TEST((*reread == *document), *text);
        }
    }
}

std::vector<bq::format::xml::write_options> const option_variants = {
    {.indent = 2},
    {.text_limit = 8},
    {.indent = 2, .text_limit = 8, .base64_line_width = 8},
    {.declaration = true},
    {.ascii = true},
    {.indent = 1, .line_ending = bq::format::line_ending::crlf},
    {.line_ending = bq::format::line_ending::crlf, .final_newline = true},
};

bool is_ascii(std::string_view text) {
    return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// `read(write(D)) == D` with each write option, `D` the Native read of each input. With
// `ascii`, a Document with a non-ASCII name fails with `invalid_value`.
BOOST_AUTO_TEST_CASE(each_native_document_written_with_each_option_reads_back) {
    for (auto const& test : selected()) {
        BOOST_TEST_CONTEXT(test.id) {
            auto const document = bq::xml.read(contents(test.input));
            BOOST_TEST_REQUIRE(document.has_value(), failure_of(document));
            for (std::size_t variant = 0; variant < option_variants.size(); ++variant) {
                BOOST_TEST_CONTEXT("option variant " << variant) {
                    auto const& options = option_variants[variant];
                    auto const text = bq::test::xml::write_text(*document, options);
                    if (options.ascii && !text.has_value()) {
                        BOOST_TEST(
                            (text.error().code == bq::format::xml::write_errc::invalid_value));
                        continue;
                    }
                    BOOST_TEST_REQUIRE(text.has_value());
                    BOOST_TEST((!options.ascii || is_ascii(*text)));
                    auto const reread = bq::xml.read(*text);
                    BOOST_TEST_REQUIRE(reread.has_value(), failure_of(reread));
                    BOOST_TEST((*reread == *document), *text);
                }
            }
        }
    }
}

// `read(write(D)) == D` with each write option, `D` the Interop read of each input with
// `whitespace = drop`. With `ascii`, a Document with non-ASCII text fails with `invalid_value`.
BOOST_AUTO_TEST_CASE(each_interop_document_written_with_each_option_reads_back) {
    bq::format::xml::read_options const drop{.whitespace = bq::format::xml::whitespace::drop};
    std::size_t ascii_writes = 0;
    for (auto const& test : selected()) {
        BOOST_TEST_CONTEXT(test.id) {
            auto const document = bq::xml.read(contents(test.input), bq::profile::interop, drop);
            BOOST_TEST_REQUIRE(document.has_value(), failure_of(document));
            for (std::size_t variant = 0; variant < option_variants.size(); ++variant) {
                BOOST_TEST_CONTEXT("option variant " << variant) {
                    auto const& options = option_variants[variant];
                    auto const text =
                        bq::test::xml::write_text(*document, options, bq::profile::interop);
                    if (options.ascii && !text.has_value()) {
                        BOOST_TEST(
                            (text.error().code == bq::format::xml::write_errc::invalid_value));
                        continue;
                    }
                    BOOST_TEST_REQUIRE(text.has_value(), "write fails");
                    if (options.ascii) {
                        BOOST_TEST(is_ascii(*text));
                        ++ascii_writes;
                    }
                    auto const reread = bq::xml.read(*text, bq::profile::interop, drop);
                    BOOST_TEST_REQUIRE(reread.has_value(), failure_of(reread));
                    BOOST_TEST((*reread == *document), *text);
                }
            }
        }
    }
    BOOST_TEST(ascii_writes > 0u);
}

// `read(write(D)) == D` and `write(read(write(D))) == write(D)`, `D` the Interop read of each
// input.
BOOST_AUTO_TEST_CASE(each_interop_document_reads_back_and_writes_the_same_text) {
    for (auto const& test : selected()) {
        if (skipped.contains(test.id)) {
            continue;
        }
        BOOST_TEST_CONTEXT(test.id) {
            auto const document = bq::xml.read(contents(test.input), bq::profile::interop);
            BOOST_TEST_REQUIRE(document.has_value(), failure_of(document));
            auto const text = bq::test::xml::write_text(*document, {}, bq::profile::interop);
            BOOST_TEST_REQUIRE(text.has_value(), "write fails");
            auto const reread = bq::xml.read(*text, bq::profile::interop);
            BOOST_TEST_REQUIRE(reread.has_value(), failure_of(reread));
            BOOST_TEST((*reread == *document), *text);
            auto const rewritten = bq::test::xml::write_text(*reread, {}, bq::profile::interop);
            BOOST_TEST_REQUIRE(rewritten.has_value(), "rewrite fails");
            BOOST_TEST(*rewritten == *text);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
