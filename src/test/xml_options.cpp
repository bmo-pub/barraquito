#include <bq/doc.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml.hpp>
#include <bq/make_tree.hpp>

#include "format_support.hpp"
#include "xml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <expected>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>

namespace {

namespace xml = bq::format::xml;

using namespace std::string_literals;
using namespace std::string_view_literals;

using bq::test::documents;
using bq::test::xml::write_text;

constexpr auto native = bq::profile::native;
constexpr auto interop = bq::profile::interop;

// Writes the Document and checks that the reader reads the same Document back.
template <class Profile, class Tree>
std::string round_trip(Tree const& tree, Profile profile, xml::write_options const& options,
                       xml::read_options const& read_options = {}) {
    auto const text = write_text(tree, options, profile);
    BOOST_TEST_REQUIRE(text.has_value(), "write fails");
    auto const back = bq::xml.read<Tree>(*text, profile, read_options);
    BOOST_TEST((back.has_value() && *back == tree), "read back from:\n" << *text);
    return *text;
}

template <class Tree>
std::string interop_drop_round_trip(Tree const& tree, xml::write_options const& options) {
    return round_trip(tree, interop, options, {.whitespace = xml::whitespace::drop});
}

bool is_ascii(std::string_view text) {
    return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

template <class Profile, class Tree>
std::string ascii_round_trip(Tree const& tree, Profile profile) {
    auto const text = round_trip(tree, profile, {.ascii = true});
    BOOST_TEST(is_ascii(text), "not ASCII: " << text);
    return text;
}

template <class Tree>
bool ascii_fails_with_invalid_value(Tree const& tree, void const* failed) {
    auto const result = write_text(tree, {.ascii = true}, interop);
    if (result.has_value()) {
        BOOST_TEST_MESSAGE("writes " << *result);
        return false;
    }
    BOOST_TEST_MESSAGE("fails with " << result.error().code.message());
    return result.error().code == xml::write_errc::invalid_value && result.error().tree == failed;
}

} // namespace

BOOST_AUTO_TEST_SUITE(xml_options)

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_chooses_text_or_base64_in_native, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "abcd"}});
    BOOST_TEST(round_trip(tree, native, {.text_limit = 4}) == "<a>abcd</a>");
    BOOST_TEST(round_trip(tree, native, {.text_limit = 3}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">YWJjZA==</a>");
    auto const longer = std::string(20000, 'a');
    auto const long_tree = bq::make_tree<Tree>({{"a", std::string_view(longer)}});
    BOOST_TEST(round_trip(long_tree, native, {.text_limit = 0}) == "<a>" + longer + "</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_limit_has_no_effect_in_interop, Tree, documents) {
    BOOST_TEST(round_trip(bq::make_tree<Tree>({{"a", "abcd"}}), interop, {.text_limit = 1}) ==
               "<a>abcd</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(base64_line_width_sets_the_base64_line_length, Tree, documents) {
    auto const tree =
        bq::make_tree<Tree>({{"a", std::string_view("\xFF\xFF\xFF\xFF\xFF\xFF\xFF")}});
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .base64_line_width = 4}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">\n ////\n ////\n /w==\n</a>");
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .base64_line_width = 8}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">\n ////////\n /w==\n</a>");
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .base64_line_width = 0}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">\n /////////w==\n</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(base64_line_width_is_used_only_with_indent, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", std::string_view("\xFF\xFF\xFF\xFF\xFF\xFF")}});
    BOOST_TEST(round_trip(tree, native, {.base64_line_width = 4}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">////////</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(base64_line_width_has_no_effect_in_interop, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", "abcdefgh"}}}});
    BOOST_TEST(interop_drop_round_trip(tree, {.indent = 1, .base64_line_width = 4}) ==
               "<r>\n <a>abcdefgh</a>\n</r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_base64_line_width_not_a_multiple_of_4_is_an_invalid_option, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"a", "x"}});
    for (auto const width : {1uz, 3uz, 6uz, 77uz}) {
        for (auto const result : {write_text(tree, {.base64_line_width = width}, native),
                                  write_text(tree, {.base64_line_width = width}, interop)}) {
            BOOST_TEST_REQUIRE(!result.has_value());
            BOOST_TEST((result.error().code == xml::write_errc::invalid_option));
            BOOST_TEST(result.error().code.message() == "invalid option value");
            BOOST_TEST((result.error().code == bq::format::errc::invalid_value));
            BOOST_TEST(result.error().offset == 0u);
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(declaration_writes_an_xml_declaration_in_native, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", ""}}}});
    BOOST_TEST(round_trip(tree, native, {.declaration = true}) ==
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?><r><a/></r>");
    BOOST_TEST(round_trip(tree, native, {.indent = 2, .declaration = true}) ==
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<r>\n  <a/>\n</r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(declaration_has_no_effect_in_interop, Tree, documents) {
    BOOST_TEST(round_trip(bq::make_tree<Tree>({{"r", ""}}), interop, {.declaration = true}) ==
               "<r/>");
    auto const declared = bq::make_tree<Tree>({{"?xml", "version=\"1.0\""}, {"r", ""}});
    BOOST_TEST(round_trip(declared, interop, {.declaration = true}) ==
               "<?xml version=\"1.0\"?><r/>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(final_newline_ends_the_output_with_one_line_ending, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", ""}}}});
    BOOST_TEST(round_trip(tree, native, {.final_newline = true}) == "<r><a/></r>\n");
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .final_newline = true}) ==
               "<r>\n <a/>\n</r>\n");
    BOOST_TEST(interop_drop_round_trip(tree, {.final_newline = true}) == "<r><a/></r>\n");
    BOOST_TEST(round_trip(tree, native,
                          {.line_ending = bq::format::line_ending::crlf, .final_newline = true}) ==
               "<r><a/></r>\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(final_newline_follows_trailing_interop_markup, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", ""}, {"!--", " c "}});
    BOOST_TEST(interop_drop_round_trip(tree, {.final_newline = true}) == "<r/><!-- c -->\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_ending_crlf_ends_every_line_with_crlf, Tree, documents) {
    auto const crlf = bq::format::line_ending::crlf;
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", ""}, {"b", "x"}}}});
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .declaration = true, .line_ending = crlf}) ==
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<r>\r\n <a/>\r\n <b>x</b>\r\n</r>");
    BOOST_TEST(interop_drop_round_trip(tree, {.indent = 1, .line_ending = crlf}) ==
               "<r>\r\n <a/>\r\n <b>x</b>\r\n</r>");
    auto const binary = bq::make_tree<Tree>({{"a", "\xFF"}});
    BOOST_TEST(round_trip(binary, native, {.indent = 1, .line_ending = crlf}) ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">\r\n /w==\r\n</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(line_ending_has_no_effect_without_indent_or_final_newline, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", ""}}}});
    auto const crlf = bq::format::line_ending::crlf;
    BOOST_TEST(round_trip(tree, native, {.line_ending = crlf}) == "<r><a/></r>");
    BOOST_TEST(round_trip(tree, interop, {.line_ending = crlf}) == "<r><a/></r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(crlf_text_in_a_payload_reads_back_the_same, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", "x\r\ny\nz"}, {"b", ""}}}});
    BOOST_TEST(round_trip(tree, native, {.indent = 1, .line_ending = bq::format::line_ending::crlf})
                   .contains("x&#xD;\ny\nz"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_writes_non_ascii_text_and_attribute_values_as_references, Tree,
                              documents) {
    auto const tree =
        bq::make_tree<Tree>({{"r",
                              {{"@", {{"x", "\xC3\xA9\"\n"}}},
                               {"a", "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\xF4\x8F\xBF\xBF<"}}}});
    BOOST_TEST(ascii_round_trip(tree, native) ==
               "<r x=\"&#x00E9;&quot;&#xA;\"><a>a&#x00E9;&#x20AC;&#x1F600;&#x10FFFF;&lt;</a></r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_writes_a_non_ascii_key_form_name_as_references, Tree,
                              documents) {
    auto const tree = bq::make_tree<Tree>({{"a \xC3\xA9", "x"}});
    BOOST_TEST(ascii_round_trip(tree, native) ==
               "<bq:key bq:name=\"a &#x00E9;\" xmlns:bq=\"urn:barraquito\">x</bq:key>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_keeps_ascii_and_base64_output_unchanged, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"r", {{"a", "x&y"}, {"b", "\xFF"}}}});
    BOOST_TEST(ascii_round_trip(tree, native) ==
               "<r xmlns:bq=\"urn:barraquito\"><a>x&amp;y</a><b bq:enc=\"b64\">/w==</b></r>");
    auto const raw = bq::make_tree<Tree>({{"r", {{"@", {{"x", "&#xE9;"}}}, {"a", "&#xE9;"}}}});
    BOOST_TEST(ascii_round_trip(raw, interop) == "<r x=\"&#xE9;\"><a>&#xE9;</a></r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_writes_a_non_ascii_native_name_in_the_key_form, Tree,
                              documents) {
    auto const element = bq::make_tree<Tree>({{"r", {{"caf\xC3\xA9", "x"}}}});
    BOOST_TEST(ascii_round_trip(element, native) ==
               "<r xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"caf&#x00E9;\">x</bq:key></r>");
    auto const root = bq::make_tree<Tree>({{"caf\xC3\xA9", "x"}});
    BOOST_TEST(ascii_round_trip(root, native) ==
               "<bq:key bq:name=\"caf&#x00E9;\" xmlns:bq=\"urn:barraquito\">x</bq:key>");
    auto const attribute = bq::make_tree<Tree>({{"r", {{"@", {{"caf\xC3\xA9", "1"}}}}}});
    BOOST_TEST(ascii_round_trip(attribute, native) ==
               "<r xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"@\"><bq:key "
               "bq:name=\"caf&#x00E9;\">1</bq:key></bq:key></r>");
    BOOST_TEST(round_trip(element, native, {}) == "<r><caf\xC3\xA9>x</caf\xC3\xA9></r>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(ascii_fails_on_any_non_ascii_byte_in_interop, Tree, documents) {
    auto const e = "\xC3\xA9"s;
    auto const fails_at_child = [](Tree const& tree, auto... path) {
        Tree const* failed = &tree;
        ((failed = &std::next(failed->children().begin(), path)->second), ...);
        return ascii_fails_with_invalid_value(tree, failed);
    };
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{e, ""}}), 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{e, ""}}}}), 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"@", {{e, "1"}}}}}}), 0, 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"@", {{"x", e}}}}}}), 0, 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", e}}), 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"#", e}, {"a", ""}}}}), 0, 0));
    BOOST_TEST(
        fails_at_child(bq::make_tree<Tree>({{"r", {{"#", "<![CDATA[" + e + "]]>"}}}}), 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"!--", e}}}}), 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"!--", e}, {"r", ""}}), 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"?pi", e}}}}), 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"r", {{"?" + e, "d"}}}}), 0, 0));
    BOOST_TEST(fails_at_child(bq::make_tree<Tree>({{"!DOCTYPE", " " + e}, {"r", ""}}), 0));
}

BOOST_AUTO_TEST_SUITE_END()
