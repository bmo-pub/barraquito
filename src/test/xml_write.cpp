#include <bq/doc.hpp>
#include <bq/format/xml/read.hpp>
#include <bq/format/xml/text.hpp>
#include <bq/format/xml/write.hpp>
#include <bq/make_tree.hpp>

#include "xml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <array>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>

namespace {

using namespace std::string_view_literals;

using bq::test::xml::documents;
using bq::test::xml::round_trips;
using bq::test::xml::write_text;
using bq::test::xml::writes_and_reads_back;

constexpr bq::xml::write_options indented{.indent = 2};

} // namespace

BOOST_AUTO_TEST_SUITE(xml_write)

// Spec "Public API": `escaped`.
BOOST_AUTO_TEST_CASE(escaped_replaces_markup_characters_and_cr) {
    BOOST_TEST(bq::xml::escaped("a<b&c>d\r") == "a&lt;b&amp;c&gt;d&#xD;");
    BOOST_TEST(bq::xml::escaped("\t\n\"'\x01\xC3\xA9") == "\t\n\"'\x01\xC3\xA9");
}

// Spec "Public API": output.
BOOST_AUTO_TEST_CASE(a_fitting_output_range_gets_the_end_iterator) {
    std::array<char, 8> out{};
    auto const result = bq::xml::write(bq::make_doc({{"a", "x"}}), out);
    BOOST_TEST_REQUIRE(result.has_value());
    BOOST_TEST((*result == out.end()));
    BOOST_TEST(std::string_view(out.data(), out.size()) == "<a>x</a>");
}

BOOST_AUTO_TEST_CASE(a_full_output_range_fails_with_the_bytes_written) {
    std::array<char, 7> out{};
    auto const result = bq::xml::write(bq::make_doc({{"a", "x"}}), out, bq::format::native);
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST(
        (result.error() == bq::xml::write_error{{bq::xml::write_errc::sink_full, 7}, nullptr}));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(each_write_overload_takes_its_options, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{"b", ""}}}});
    BOOST_TEST(write_text(tree).value() == "<a><b/></a>");
    BOOST_TEST(write_text(tree, indented, bq::format::native).value() == "<a>\n  <b/>\n</a>");
}

// Spec "Native Profile": element names and Payloads as text.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_lone_element_child_is_the_root_element, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", "text"}}), "<a>text</a>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"p:a:b", ""}}), "<p:a:b/>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"\xC3\xA9t\xC3\xA9", "\xE2\x82\xAC"}}),
                                     "<\xC3\xA9t\xC3\xA9>\xE2\x82\xAC</\xC3\xA9t\xC3\xA9>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_whitespace_only_leaf_payload_is_kept, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"b", " \n\t"}}}}),
                                     "<a><b> \n\t</b></a>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(text_escapes_markup_characters_and_cr, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", "x<y&z>w\r\n'\""}}),
                                     "<a>x&lt;y&amp;z&gt;w&#xD;\n'\"</a>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_names_are_written_in_order, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>(
            {{"r", {{bq::append("k"sv), "1"}, {"j", ""}, {bq::append("k"sv), "2"}}}}),
        "<r><k>1</k><j/><k>2</k></r>"));
}

// Spec "Native Profile": `@` written as XML attributes.
BOOST_AUTO_TEST_CASE_TEMPLATE(fitting_xml_attributes_are_written_in_order, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{"@", {{"z", "1"}, {"b", ""}, {"p:q", "3"}}}}}}),
        "<a z=\"1\" b=\"\" p:q=\"3\"/>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(xml_attribute_values_escape_tab_lf_cr_quote_amp_and_lt, Tree,
                              documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"v", "\t\n\r\"&<>'"}}}}}}),
                                     "<a v=\"&#x9;&#xA;&#xD;&quot;&amp;&lt;>'\"/>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_xml_attributes_only_is_text, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{bq::self, "t"}, {"@", {{"x", "1"}}}}}}), "<a x=\"1\">t</a>"));
}

// Spec "Native Profile": bare `#` text in mixed content.
BOOST_AUTO_TEST_CASE_TEMPLATE(mixed_content_is_written_as_text_and_elements, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>(
            {{"a", {{bq::append("#"sv), "w1"}, {"b", ""}, {bq::append("#"sv), "w3"}}}}),
        "<a>w1<b/>w3</a>"));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{"@", {{"x", "1"}}}, {"#", " t "}, {"b", "u"}}}}),
        "<a x=\"1\"> t <b>u</b></a>"));
}

// Spec "Native Profile": the Document root.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_root_that_is_not_one_element_is_bq_root, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{bq::self, "p"}}),
                                     "<bq:root xmlns:bq=\"urn:barraquito\">p</bq:root>"));
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"a", "1"}, {"b", ""}}),
                              "<bq:root xmlns:bq=\"urn:barraquito\"><a>1</a><b/></bq:root>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"@", {{"x", "1"}}}}),
                                     "<bq:root x=\"1\" xmlns:bq=\"urn:barraquito\"/>"));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"#", "t"}}),
        "<bq:root xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"#\">t</bq:key></bq:root>"));
    BOOST_TEST(writes_and_reads_back(Tree(), "<bq:root xmlns:bq=\"urn:barraquito\"/>"));
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"@", {{"x", "1"}}}, {"a", ""}}),
                              "<bq:root x=\"1\" xmlns:bq=\"urn:barraquito\"><a/></bq:root>"));
}

// Spec "Native Profile": the declaration only when a Marker is written.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_marker_below_the_root_declares_the_namespace, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"r", {{"@", {{"v", "1"}}}, {"a", {{"b c", ""}}}}}}),
        "<r v=\"1\" xmlns:bq=\"urn:barraquito\"><a><bq:key bq:name=\"b c\"/></a></r>"));
    BOOST_TEST(write_text(bq::make_tree<Tree>({{"r", {{"a", {{"b", "x"}}}}}})).value() ==
               "<r><a><b>x</b></a></r>");
}

// Spec "Native Profile": Key Form for a Key that is not an element name.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_is_not_a_name_takes_the_key_form, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"r", {{"a b", "x"}, {"", ""}, {"1a", "y"}, {"bq:x", "z"}}}}),
        "<r xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"a b\">x</bq:key>"
        "<bq:key bq:name=\"\"/><bq:key bq:name=\"1a\">y</bq:key>"
        "<bq:key bq:name=\"bq:x\">z</bq:key></r>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a\tb", ""}}),
                                     "<bq:key bq:name=\"a&#x9;b\" xmlns:bq=\"urn:barraquito\"/>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_that_is_not_text_is_base64, Tree, documents) {
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"r", {{"\xFF", "x"}, {"\x01", ""}}}}),
                              "<r xmlns:bq=\"urn:barraquito\"><bq:key bq:name64=\"/w==\">x</bq:key>"
                              "<bq:key bq:name64=\"AQ==\"/></r>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_key_form_has_xml_attributes_and_children, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"r", {{"a b", {{"@", {{"x", "1"}}}, {"c", "2"}}}}}}),
        "<r xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"a b\" x=\"1\"><c>2</c></bq:key></r>"));
}

// Spec "Native Profile": Payload Form, 16 KiB of `Char` as text, else base64.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_up_to_16_kib_is_text, Tree, documents) {
    auto const longest = std::string(16384, 'a');
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", std::string_view(longest)}}),
                                     "<a>" + longest + "</a>"));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_longer_payload_is_base64, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", std::string_view(std::string(16385, 'a'))}});
    auto const text = write_text(tree).value();
    BOOST_TEST(text.size() ==
               "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\"></a>"sv.size() + 21848);
    BOOST_TEST(text.starts_with("<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">YWFh"));
    BOOST_TEST(text.ends_with("YWFhYWE=</a>"));
    BOOST_TEST((bq::xml::read<Tree>(text).value() == tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_that_is_not_char_is_base64, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", "x\x01"}}),
                                     "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">eAE=</a>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", "\xFF\xFE"}}),
                                     "<a bq:enc=\"b64\" xmlns:bq=\"urn:barraquito\">//4=</a>"));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", "\r"}}), "<a>&#xD;</a>"));
}

// Spec "Native Profile": Payload beside Children.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_an_element_child_is_bq_payload, Tree, documents) {
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"b", ""}}}}),
                              "<a xmlns:bq=\"urn:barraquito\"><bq:payload>p</bq:payload><b/></a>"));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{bq::self, "\xFF"}, {"@", {{"x", "1"}}}, {"b", ""}}}}),
        "<a x=\"1\" xmlns:bq=\"urn:barraquito\"><bq:payload bq:enc=\"b64\">/w==</bq:payload>"
        "<b/></a>"));
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"a", {{bq::self, "p"}, {"#", "t"}}}}),
                              "<a xmlns:bq=\"urn:barraquito\"><bq:payload>p</bq:payload>t</a>"));
}

// Spec "Native Profile": an `@` that does not fit takes the Key Form.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_attribute_entry_that_does_not_fit_takes_the_key_form, Tree,
                              documents) {
    auto const key_form = [](std::string_view children) {
        return "<a xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"@\">" + std::string(children) +
               "</bq:key></a>";
    };
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{"@", {{bq::append("x"sv), "1"}, {bq::append("x"sv), "2"}}}}}}),
        key_form("<x>1</x><x>2</x>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"bq:x", "1"}}}}}}),
                                     key_form("<bq:key bq:name=\"bq:x\">1</bq:key>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"xmlns:bq", "u"}}}}}}),
                                     key_form("<xmlns:bq>u</xmlns:bq>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"1x", "1"}}}}}}),
                                     key_form("<bq:key bq:name=\"1x\">1</bq:key>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"x", "\xFF"}}}}}}),
                                     key_form("<x bq:enc=\"b64\">/w==</x>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"x", {{"y", ""}}}}}}}}),
                                     key_form("<x><y/></x>")));
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{bq::self, "p"}, {"x", "1"}}}}}}),
                              key_form("<bq:payload>p</bq:payload><x>1</x>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", ""}}}}),
                                     "<a xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"@\"/></a>"));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>(
            {{"a", {{bq::append("@"sv), {{"x", "1"}}}, {bq::append("@"sv), {{"y", "2"}}}}}}),
        "<a x=\"1\" xmlns:bq=\"urn:barraquito\"><bq:key bq:name=\"@\"><y>2</y></bq:key></a>"));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{"b", ""}, {"@", {{"x", "1"}}}}}}),
        "<a xmlns:bq=\"urn:barraquito\"><b/><bq:key bq:name=\"@\"><x>1</x></bq:key></a>"));
}

// Spec "Native Profile": a `#` that is not bare text takes the Key Form.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_entry_that_is_not_bare_text_takes_the_key_form, Tree,
                              documents) {
    auto const marked = [](std::string_view attributes, std::string_view content) {
        return "<a" + std::string(attributes) + " xmlns:bq=\"urn:barraquito\">" +
               std::string(content) + "</a>";
    };
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"#", "x"}}}}),
                                     marked("", "<bq:key bq:name=\"#\">x</bq:key>")));
    BOOST_TEST(
        writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"@", {{"x", "1"}}}, {"#", "t"}}}}),
                              marked(" x=\"1\"", "<bq:key bq:name=\"#\">t</bq:key>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"#", " "}, {"b", ""}}}}),
                                     marked("", "<bq:key bq:name=\"#\"> </bq:key><b/>")));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>(
            {{"a", {{bq::append("#"sv), "x"}, {bq::append("#"sv), "y"}, {"b", ""}}}}),
        marked("", "x<bq:key bq:name=\"#\">y</bq:key><b/>")));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>({{"a", {{"#", "\xFF"}, {"b", ""}}}}),
        marked("", "<bq:key bq:name=\"#\" bq:enc=\"b64\">/w==</bq:key><b/>")));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", {{"#", {{"c", ""}}}, {"b", ""}}}}),
                                     marked("", "<bq:key bq:name=\"#\"><c/></bq:key><b/>")));
    BOOST_TEST(writes_and_reads_back(
        bq::make_tree<Tree>(
            {{"a", {{bq::append("#"sv), " "}, {bq::append("#"sv), "x"}, {"b", ""}}}}),
        marked("", "<bq:key bq:name=\"#\"> </bq:key>x<b/>")));
}

// Spec "Layout": `indent` 0 and 2.
BOOST_AUTO_TEST_CASE_TEMPLATE(nested_elements_are_laid_out_by_indent, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"r", {{"@", {{"v", "1"}}}, {"a", {{"b", "x"}, {"c", ""}}}, {"d", " "}}}});
    BOOST_TEST(writes_and_reads_back(tree, "<r v=\"1\"><a><b>x</b><c/></a><d> </d></r>"));
    BOOST_TEST(writes_and_reads_back(tree,
                                     "<r v=\"1\">\n"
                                     "  <a>\n"
                                     "    <b>x</b>\n"
                                     "    <c/>\n"
                                     "  </a>\n"
                                     "  <d> </d>\n"
                                     "</r>",
                                     indented));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indent_adds_nothing_inside_mixed_content_or_leaves, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"r",
          {{"p", {{bq::append("#"sv), "w1"}, {"b", {{"i", "x"}}}, {bq::append("#"sv), "w3"}}},
           {"q", "line\nline"}}}});
    BOOST_TEST(writes_and_reads_back(tree,
                                     "<r>\n"
                                     "  <p>w1<b><i>x</i></b>w3</p>\n"
                                     "  <q>line\nline</q>\n"
                                     "</r>",
                                     indented));
    BOOST_TEST(write_text(bq::make_tree<Tree>({{"a", ""}}), indented).value() == "<a/>");
}

// Spec "Layout": base64 on one line, or on lines of 76 characters with `indent`.
BOOST_AUTO_TEST_CASE_TEMPLATE(base64_is_wrapped_by_indent, Tree, documents) {
    auto const bytes = std::string(60, '\xFF');
    auto const tree = bq::make_tree<Tree>({{"r",
                                            {{"a", "\xFF"},
                                             {"b", std::string_view(bytes)},
                                             {"c", {{bq::self, "\xFF"}, {"d", ""}}}}}});
    auto const line = std::string(76, '/');
    BOOST_TEST(writes_and_reads_back(
        tree, "<r xmlns:bq=\"urn:barraquito\"><a bq:enc=\"b64\">/w==</a>"
              "<b bq:enc=\"b64\">" +
                  line +
                  "////</b>"
                  "<c><bq:payload bq:enc=\"b64\">/w==</bq:payload><d/></c></r>"));
    BOOST_TEST(writes_and_reads_back(tree,
                                     "<r xmlns:bq=\"urn:barraquito\">\n"
                                     "  <a bq:enc=\"b64\">\n"
                                     "    /w==\n"
                                     "  </a>\n"
                                     "  <b bq:enc=\"b64\">\n"
                                     "    " +
                                         line +
                                         "\n"
                                         "    ////\n"
                                         "  </b>\n"
                                         "  <c>\n"
                                         "    <bq:payload bq:enc=\"b64\">\n"
                                         "      /w==\n"
                                         "    </bq:payload>\n"
                                         "    <d/>\n"
                                         "  </c>\n"
                                         "</r>",
                                     indented));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(indent_lays_out_bq_payload_and_bq_root, Tree, documents) {
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"r", {{bq::self, "p q"}, {"a", ""}}}}),
                                     "<r xmlns:bq=\"urn:barraquito\">\n"
                                     "  <bq:payload>p q</bq:payload>\n"
                                     "  <a/>\n"
                                     "</r>",
                                     indented));
    BOOST_TEST(writes_and_reads_back(bq::make_tree<Tree>({{"a", ""}, {"b", {{"c", ""}}}}),
                                     "<bq:root xmlns:bq=\"urn:barraquito\">\n"
                                     "  <a/>\n"
                                     "  <b>\n"
                                     "    <c/>\n"
                                     "  </b>\n"
                                     "</bq:root>",
                                     indented));
}

// Spec "Native Profile": Native round trip of the JSON test Documents (ubjson_write.cpp, from
// json_read.cpp), with the 16 KiB limit of XML.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_json_test_documents_survive_a_native_round_trip, Tree,
                              documents) {
    auto const longest_text = std::string(16384, 'a');
    auto const long_text = longest_text + 'a';
    auto const trees = {
        Tree(),
        bq::make_tree<Tree>({{bq::self, "plain"}}),
        bq::make_tree<Tree>({{"a", "1"}, {"b", {{"c", "2"}, {bq::self, "p"}}}, {"$d", ""}}),
        bq::make_tree<Tree>({{bq::append(""sv), "x"}, {bq::append(""sv), {{"y", "z"}}}}),
        bq::make_tree<Tree>({{bq::self, "p"}, {bq::append("k"sv), "1"}, {bq::append("k"sv)}}),
        bq::make_tree<Tree>({{bq::append("a"sv), "1"}, {"b", "2"}, {bq::append("a"sv), "3"}}),
        bq::make_tree<Tree>({{"$", "dollar"}, {"$key", "k"}, {"$$items", "i"}}),
        bq::make_tree<Tree>({
            {"leaf", "\x00\x01\xFF"sv},
            {"longest", std::string_view(longest_text)},
            {"long", std::string_view(long_text)},
            {"controls", "a\x01\x7F"},
            {"del", "\x7F"},
            {"c1", "a\xC2\x85"},
            {"beside", {{bq::self, "\xFE"}, {bq::append(""sv), "x"}}},
            {"\xFF", {{"x", "2"}, {"\xC0\x80", "\x00"sv}}},
            {std::string_view(long_text), "v"},
            {bq::append("\x01"sv)},
            {bq::append("\x01"sv), {{bq::self, "p"}, {"$env", "e"}}},
            {"$env", {{"$key", "k"}, {"$tree", "t"}}},
            {"$b64:AQ", "named like a binary key"},
            {"same", {{bq::append("\xFE"sv), "1"}, {bq::append("\xFE"sv), {{bq::self, "\xFF"}}}}},
            {"$b64", "/w"},
            {"list", {{bq::append(""sv), "\xFF"}, {bq::append(""sv), {{"\xFF"}}}}},
        }),
        bq::make_tree<Tree>({{bq::self, "\x00"sv}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree));
        BOOST_TEST(round_trips(tree, indented));
    }
}

// Spec "Native Profile": Native round trip of the YAML test Document (yaml_read.cpp) and the
// TOML test Documents (toml_read.cpp).
BOOST_AUTO_TEST_CASE_TEMPLATE(the_yaml_and_toml_test_documents_survive_a_native_round_trip, Tree,
                              documents) {
    auto const long_text = std::string(16384, 'a');
    auto const trees = {
        bq::make_tree<Tree>({
            {"name", "barraquito"},
            {"$schema", "$$"},
            {"$", "dollar"},
            {"a$b", {{bq::self, "beside"}, {bq::append(""sv), "x"}, {bq::append(""sv), "y"}}},
            {"list", {{bq::append(""sv), "1"}, {bq::append(""sv), {{bq::append(""sv), "2"}}}}},
            {bq::append("item"sv), "true"},
            {bq::append("item"sv), "null"},
            {bq::append(""sv), "\"quoted\"\\\b\f\n\r\t caf\xC3\xA9 \xE2\x80\xA8 \xEF\xBB\xBF"},
            {"empty"},
            {"", "empty key"},
            {"lines", "one\ntwo\n"},
            {"long", std::string_view(long_text)},
            {"wrapped", std::string(300, 'w') + " " + std::string(100, 'x')},
            {std::string(1100, 'k'), "long key"},
            {"pairs",
             {{bq::append("a"sv), "1"}, {bq::append("b"sv), "2"}, {bq::append("a"sv), "3"}}},
            {"nested", {{"deeper", bq::make_tree<Tree>({{bq::self, "p"}, {"leaf", ""}})}}},
        }),
        bq::make_tree<Tree>({{"a", {{"x", "1"}, {"c", {{"y", "2"}}}}}, {"b"}}),
        bq::make_tree<Tree>(
            {{"tool", {{"my tool", {{"ruff", {{"line-length", "88"}}}}}, {"name", "t"}}}}),
        bq::make_tree<Tree>({
            {"basic", "a\tb\"\\\b\f\n\r\xC3\xA9\xF0\x9F\x98\x80"},
            {"literal", "C:\\x \"q\""},
            {"multi", "one\n\ttwo"},
            {"joined", "a b"},
            {"crlf", "a\r\nb"},
            {"quotes", "\"\"a\"\""},
            {"literal_multi", "x\\\n'y''"},
            {"quoted key", "v"},
            {"literal key"},
        }),
        bq::make_tree<Tree>({
            {"list",
             {{bq::append(""sv), "x"},
              {bq::append(""sv), {{bq::append(""sv), "y"}, {bq::append(""sv), "z"}}},
              {bq::append(""sv)}}},
            {"flat", {{bq::append(""sv), "a"}, {bq::append(""sv), "b"}}},
        }),
        bq::make_tree<Tree>({{"point", {{"x", "1"}, {"y", {{"z", {{bq::append(""sv), "2"}}}}}}}}),
        bq::make_tree<Tree>({{"kA", "\0\x7f\xC3\xA9\x1B"sv}, {"m", "\x1B[0mA"}}),
    };
    for (auto const& tree : trees) {
        BOOST_TEST(round_trips(tree));
        BOOST_TEST(round_trips(tree, indented));
    }
}

BOOST_AUTO_TEST_SUITE_END()
