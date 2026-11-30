#include <bq/doc.hpp>
#include <bq/format/xml.hpp>
#include <bq/make_tree.hpp>

#include "xml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace std::string_view_literals;

using bq::format::xml::read_errc;
using bq::format::xml::write_errc;
using bq::test::documents;
using bq::test::xml::chunk_size_scope;
using bq::test::xml::fails_at;
using bq::test::xml::reads_as;
using bq::test::xml::write_text;

constexpr auto interop = bq::profile::interop;
constexpr bq::format::xml::write_options indented{.indent = 2};

template <class Tree>
bool interop_reads_as(std::string_view text, Tree const& expected) {
    return reads_as(text, expected, {}, interop);
}

template <class Tree>
std::string interop_written(Tree const& tree, bq::format::xml::write_options options = {}) {
    auto const text = write_text(tree, options, interop);
    if (!text) {
        BOOST_TEST_MESSAGE("write fails: " << text.error().code.message());
        return "write fails";
    }
    return *text;
}

// The Interop read of `text` writes back to `text` byte for byte.
template <class Tree>
bool round_trips_byte_exact(std::string_view text) {
    auto const tree = bq::xml.read<Tree>(text, interop);
    if (!tree) {
        BOOST_TEST_MESSAGE("read fails: " << tree.error().code.message());
        return false;
    }
    auto const written = interop_written(*tree);
    BOOST_TEST_MESSAGE("writes " << written);
    return written == text;
}

// The Interop write of `tree` fails with `errc`, at `offset`, on `failed` (inside `tree`).
template <class Tree>
bool write_fails(Tree const& tree, write_errc errc, std::size_t offset, Tree const& failed) {
    auto const text = write_text(tree, {}, interop);
    if (text) {
        BOOST_TEST_MESSAGE("writes " << *text);
        return false;
    }
    BOOST_TEST_MESSAGE("error " << text.error().code.message() << " at " << text.error().offset);
    return text.error() == bq::format::xml::write_error{{errc, offset}, &failed};
}

template <class Tree>
Tree const& child(Tree const& tree, std::size_t index) {
    auto it = std::ranges::begin(tree.children());
    std::ranges::advance(it, static_cast<std::ptrdiff_t>(index));
    return it->second;
}

// `<a>` + `text` + `</a>` in the Interop Profile.
template <class Tree>
Tree leaf(std::string_view text) {
    return bq::make_tree<Tree>({{"a", text}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(xml_interop)

// Spec "Interop Profile: Reading": raw text keeps references inline.
BOOST_AUTO_TEST_CASE_TEMPLATE(text_keeps_references_as_written, Tree, documents) {
    BOOST_TEST(interop_reads_as("<a>x&amp;y&#x41;</a>", leaf<Tree>("x&amp;y&#x41;")));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_internal_entity_reference_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<!DOCTYPE a [<!ENTITY e 'x<b/>'>]><a>1&e;2</a>",
        bq::make_tree<Tree>({{"!DOCTYPE", " a [<!ENTITY e 'x<b/>'>]"}, {"a", "1&e;2"}})));
}

// Expat tests/basic_tests.c (MIT), test_ext_entity_set_encoding.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_external_entity_reference_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<!DOCTYPE doc [\n"
        "  <!ENTITY en SYSTEM 'http://example.org/dummy.ent'>\n"
        "]>\n"
        "<doc>&en;</doc>",
        bq::make_tree<Tree>(
            {{"!DOCTYPE", " doc [\n  <!ENTITY en SYSTEM 'http://example.org/dummy.ent'>\n]"},
             {"#", "\n"},
             {"doc", "&en;"}})));
}

// Expat tests/basic_tests.c (MIT), test_wfc_undeclared_entity_with_external_subset.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_skipped_entity_reference_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<!DOCTYPE doc SYSTEM 'foo'>\n"
        "<doc>&entity;</doc>",
        bq::make_tree<Tree>(
            {{"!DOCTYPE", " doc SYSTEM 'foo'"}, {"#", "\n"}, {"doc", "&entity;"}})));
}

// Expat tests/basic_tests.c (MIT), test_cdata_default.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_cdata_section_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as("<doc><![CDATA[Hello\nworld]]></doc>",
                                bq::make_tree<Tree>({{"doc", "<![CDATA[Hello\nworld]]>"}})));
}

// Expat tests/basic_tests.c (MIT), test_line_and_column_numbers_inside_handlers.
BOOST_AUTO_TEST_CASE_TEMPLATE(line_ends_are_kept_as_written, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<a>\n  <b>\r\n    <c/>\r  </b>\n</a>",
        bq::make_tree<Tree>(
            {{"a",
              {{bq::append("#"sv), "\n  "},
               {"b", {{bq::append("#"sv), "\r\n    "}, {"c", ""}, {bq::append("#"sv), "\r  "}}},
               {bq::append("#"sv), "\n"}}}})));
}

// Spec "Interop Profile: Reading": with `whitespace = keep`, every text piece is a `#` Entry, in
// the Document root too.
BOOST_AUTO_TEST_CASE_TEMPLATE(whitespace_pieces_are_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "\n<a> <b/>x <c> </c></a>\n ",
        bq::make_tree<Tree>(
            {{bq::append("#"sv), "\n"},
             {"a", {{bq::append("#"sv), " "}, {"b", ""}, {bq::append("#"sv), "x "}, {"c", " "}}},
             {bq::append("#"sv), "\n "}})));
}

// Spec "Interop Profile: Reading": raw XML attribute values.
BOOST_AUTO_TEST_CASE_TEMPLATE(attribute_values_are_kept_as_written, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<a x = \"1&amp;2&#x9;\"\ty='a\tb\nc&lt;' z=\"'\"/>",
        bq::make_tree<Tree>(
            {{"a", {{"@", {{"x", "1&amp;2&#x9;"}, {"y", "a\tb\nc&lt;"}, {"z", "'"}}}}}})));
}

// Expat tests/basic_tests.c (MIT), test_duplicate_cdata_attribute_multiple_attlistdecl.
BOOST_AUTO_TEST_CASE_TEMPLATE(attlist_defaults_are_omitted, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<!DOCTYPE doc [\n"
        "  <!ATTLIST doc attribute CDATA 'expected'>\n"
        "]>\n"
        "<doc x='1'/>\n",
        bq::make_tree<Tree>({{"!DOCTYPE", " doc [\n  <!ATTLIST doc attribute CDATA "
                                          "'expected'>\n]"},
                             {bq::append("#"sv), "\n"},
                             {"doc", {{"@", {{"x", "1"}}}}},
                             {bq::append("#"sv), "\n"}})));
}

// Spec "Interop Profile: Reading": `!DOCTYPE` byte for byte, with its internal subset.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_doctype_is_kept_byte_for_byte, Tree, documents) {
    auto const subset = " a PUBLIC '-//p' \"s\" [\n<!-- c -->\n<?p d?>\n"
                        "<!ENTITY % pe 'x'>%pe;\n<!ELEMENT a (#PCDATA)>\n]"sv;
    BOOST_TEST(interop_reads_as("<!DOCTYPE" + std::string(subset) + "><a/>",
                                bq::make_tree<Tree>({{"!DOCTYPE", subset}, {"a", ""}})));
}

// Spec "Interop Profile": the reader and Interop input in UTF-16.
BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_input_reads_as_utf8, Tree, documents) {
    auto const utf16 =
        "\xFF\xFE<\0a\0 \0x\0=\0'\0\xE9\0&\0a\0m\0p\0;\0'\0>\0&\0l\0t\0;\0<\0/\0a\0>\0"sv;
    BOOST_TEST(interop_reads_as(
        utf16,
        bq::make_tree<Tree>({{"a", {{"@", {{"x", "\xC3\xA9&amp;"}}}, {bq::self, "&lt;"}}}})));
}

// Spec "Public API": chunks; the result does not depend on where chunks end.
BOOST_AUTO_TEST_CASE_TEMPLATE(chunked_feeding_gives_the_same_document, Tree, documents) {
    auto const text = "<!DOCTYPE r [<!ENTITY e 'v'>]>\n<r a='&lt;v&#x41;' b=\"\xC3\xA9\">t&amp;"
                      "\xC3\xA9<![CDATA[<c>]]>\xE2\x82\xAC<s>\xF0\x9F\x98\x80 &e;</s>\r\nend</r>"sv;
    auto const expected = bq::xml.read<Tree>(text, interop).value();
    BOOST_TEST((expected == bq::make_tree<Tree>(
                                {{"!DOCTYPE", " r [<!ENTITY e 'v'>]"},
                                 {"#", "\n"},
                                 {"r",
                                  {{"@", {{"a", "&lt;v&#x41;"}, {"b", "\xC3\xA9"}}},
                                   {bq::append("#"sv), "t&amp;\xC3\xA9<![CDATA[<c>]]>\xE2\x82\xAC"},
                                   {"s", "\xF0\x9F\x98\x80 &e;"},
                                   {bq::append("#"sv), "\r\nend"}}}})));
    for (std::size_t const size : {1, 2, 7}) {
        BOOST_TEST_CONTEXT(size) {
            chunk_size_scope const scope(size);
            BOOST_TEST((bq::xml.read<Tree>(text, interop).value() == expected));
        }
    }
}

// Spec "Reading": limits; `!DOCTYPE` and `#` in the Document root count.
BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_counts_the_doctype_and_root_pieces, Tree, documents) {
    // Entries: root 1, !DOCTYPE 2, # 3, a 4, # 5.
    auto const text = "<!DOCTYPE a>\n<a/>\n"sv;
    BOOST_TEST(bq::xml.read<Tree>(text, interop, {.max_entries = 5}).has_value());
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 18, 3, 1, {.max_entries = 4}, interop));
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 13, 2, 1, {.max_entries = 3}, interop));
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 11, 1, 12, {.max_entries = 1}, interop));
}

// Expat tests/basic_tests.c (MIT), test_comment_handled_in_default.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_comment_in_the_document_root_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<!-- This is a comment -->\n<doc/>",
        bq::make_tree<Tree>({{"!--", " This is a comment "}, {"#", "\n"}, {"doc", ""}})));
}

// Expat tests/basic_tests.c (MIT), test_pi_handled_in_default.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_pi_in_the_document_root_is_kept, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<?test processing instruction?>\n<doc/>",
        bq::make_tree<Tree>({{"?test", "processing instruction"}, {"#", "\n"}, {"doc", ""}})));
}

// Spec "Interop Profile: Reading": an element with a kept comment or PI takes `#` pieces.
BOOST_AUTO_TEST_CASE_TEMPLATE(comments_and_pis_in_an_element_split_text, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<a>x<!--c-->y<?p  d ?></a>",
        bq::make_tree<Tree>(
            {{"a",
              {{bq::append("#"sv), "x"}, {"!--", "c"}, {bq::append("#"sv), "y"}, {"?p", "d "}}}})));
    BOOST_TEST(interop_reads_as("<a><!----></a>", bq::make_tree<Tree>({{"a", {{"!--", ""}}}})));
}

// Spec "Interop Profile: Reading": an empty PI has no Payload.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_pi_has_no_payload, Tree, documents) {
    BOOST_TEST(interop_reads_as("<a><?p?><?q ?></a>",
                                bq::make_tree<Tree>({{"a", {{"?p", ""}, {"?q", ""}}}})));
}

// Spec "Interop Profile: Reading": comments and PIs in the internal subset stay in `!DOCTYPE`.
BOOST_AUTO_TEST_CASE_TEMPLATE(comments_and_pis_in_the_doctype_stay_in_it, Tree, documents) {
    BOOST_TEST(
        interop_reads_as("<!DOCTYPE a [<!--c--><?p d?>]><a/>",
                         bq::make_tree<Tree>({{"!DOCTYPE", " a [<!--c--><?p d?>]"}, {"a", ""}})));
    BOOST_TEST(reads_as("<!DOCTYPE a [<!--c-->]><a/>",
                        bq::make_tree<Tree>({{"!DOCTYPE", " a [<!--c-->]"}, {"a", ""}}),
                        {.comments = bq::format::xml::comments::drop}, interop));
}

// Expat tests/basic_tests.c (MIT), test_attribute_enum_value.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_declaration_is_the_first_entry, Tree, documents) {
    BOOST_TEST(interop_reads_as("<?xml version='1.0' standalone='no'?>\n"
                                "<!DOCTYPE animal SYSTEM 'test.dtd'>\n"
                                "<animal/>",
                                bq::make_tree<Tree>({{"?xml", "version=\"1.0\" standalone=\"no\""},
                                                     {bq::append("#"sv), "\n"},
                                                     {"!DOCTYPE", " animal SYSTEM 'test.dtd'"},
                                                     {bq::append("#"sv), "\n"},
                                                     {"animal", ""}})));
}

// Spec "Interop Profile: Reading": `?xml` is built from its parts; a UTF-8 `encoding` is kept as
// written.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_declaration_is_built_from_its_parts, Tree, documents) {
    BOOST_TEST(interop_reads_as("<?xml version = '1.1'  encoding=\"utf-8\" standalone='yes' ?><a/>",
                                bq::make_tree<Tree>({{"?xml", "version=\"1.1\" encoding=\"utf-8\" "
                                                              "standalone=\"yes\""},
                                                     {"a", ""}})));
    BOOST_TEST(interop_reads_as("<?xml version=\"1.0\"?><a/>",
                                bq::make_tree<Tree>({{"?xml", "version=\"1.0\""}, {"a", ""}})));
}

// Expat tests/basic_tests.c (MIT), test_danish_latin1: a non-UTF-8 `encoding` is removed.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_latin1_declaration_loses_its_encoding, Tree, documents) {
    BOOST_TEST(interop_reads_as(
        "<?xml version='1.0' encoding='iso-8859-1'?>\n"
        "<e>J\xF8rgen \xE6\xF8\xE5\xC6\xD8\xC5</e>",
        bq::make_tree<Tree>(
            {{"?xml", "version=\"1.0\""},
             {"#", "\n"},
             {"e", "J\xC3\xB8rgen \xC3\xA6\xC3\xB8\xC3\xA5\xC3\x86\xC3\x98\xC3\x85"}})));
}

// Spec "Reading": limits; `?xml`, `!--` and `?target` count.
BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_counts_the_declaration_comments_and_pis, Tree,
                              documents) {
    // Entries: root 1, ?xml 2, !-- 3, a 4, ?p 5.
    auto const text = "<?xml version='1.0'?><!--c--><a><?p?></a>"sv;
    BOOST_TEST(bq::xml.read<Tree>(text, interop, {.max_entries = 5}).has_value());
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 32, 1, 33, {.max_entries = 4}, interop));
    BOOST_TEST(
        fails_at<Tree>(text, read_errc::entry_limit, 21, 1, 22, {.max_entries = 2}, interop));
    BOOST_TEST(fails_at<Tree>(text, read_errc::entry_limit, 0, 1, 1, {.max_entries = 1}, interop));
}

// Spec "Interop Profile: Reading": `whitespace = drop` drops whitespace-only pieces, in the
// Document root too; a leaf keeps its whitespace text.
BOOST_AUTO_TEST_CASE_TEMPLATE(whitespace_drop_drops_whitespace_pieces, Tree, documents) {
    auto const text = "\n<a> <b/>x <c> </c><!--k--> </a>\n "sv;
    BOOST_TEST(
        reads_as(text,
                 bq::make_tree<Tree>(
                     {{"a", {{"b", ""}, {bq::append("#"sv), "x "}, {"c", " "}, {"!--", "k"}}}}),
                 {.whitespace = bq::format::xml::whitespace::drop}, interop));
}

// Spec "Interop Profile: Reading": `comments = drop` skips comments as in Native; text split only
// by a comment is one piece.
BOOST_AUTO_TEST_CASE_TEMPLATE(comments_drop_joins_text_across_a_comment, Tree, documents) {
    constexpr bq::format::xml::read_options drop{.comments = bq::format::xml::comments::drop};
    BOOST_TEST(reads_as("<!--r--><a>x<!--c-->y</a><!--e-->", leaf<Tree>("xy"), drop, interop));
    BOOST_TEST(
        reads_as("<a>x<!--c-->y<?p?>z</a>",
                 bq::make_tree<Tree>(
                     {{"a", {{bq::append("#"sv), "xy"}, {"?p", ""}, {bq::append("#"sv), "z"}}}}),
                 drop, interop));
}

// Spec "Public API": the Native read ignores `whitespace` and `comments`.
BOOST_AUTO_TEST_CASE_TEMPLATE(native_ignores_the_interop_read_options, Tree, documents) {
    auto const text = "<a> <b/>x<!--c-->y<?p?></a>"sv;
    auto const expected = bq::make_tree<Tree>({{"a", {{"b", ""}, {"#", "xy"}}}});
    BOOST_TEST(reads_as(text, expected));
    BOOST_TEST(reads_as(text, expected,
                        {.whitespace = bq::format::xml::whitespace::keep,
                         .comments = bq::format::xml::comments::keep}));
}

// Spec "Reading": Expat errors pass through the Interop Profile.
BOOST_AUTO_TEST_CASE_TEMPLATE(expat_errors_pass_through, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<a>&e;</a>", read_errc::syntax, 3, 1, 4, {}, interop));
    BOOST_TEST(fails_at<Tree>("<a x='1' x='2'/>", read_errc::syntax, 9, 1, 10, {}, interop));
    BOOST_TEST(fails_at<Tree>("<a>\xFF</a>", read_errc::invalid_text, 3, 1, 4, {}, interop));
    BOOST_TEST(fails_at<Tree>("", read_errc::unexpected_end, 0, 1, 1, {}, interop));
}

// Spec "Interop Profile: Writing": input already in the writer's normal form writes back byte
// for byte.
BOOST_AUTO_TEST_CASE_TEMPLATE(normal_form_input_round_trips_byte_for_byte, Tree, documents) {
    BOOST_TEST(round_trips_byte_exact<Tree>(
        "<!DOCTYPE a [\n<!-- c -->\n<!ENTITY e 'x'>\n<!ATTLIST a d CDATA 'v'>\n]>\n"
        "<a x=\"1&amp;&#x9;\t\" y='\"'>t&e;<![CDATA[<]]>]&#x41;\r\n<b/> <c>&lt;</c></a>\n"));
    BOOST_TEST(round_trips_byte_exact<Tree>("<a/>"));
}

// Spec "Interop Profile: Writing": not byte-exact; tags, quotes and empty elements are
// normalized.
BOOST_AUTO_TEST_CASE_TEMPLATE(tags_and_quotes_are_normalized, Tree, documents) {
    auto const tree = bq::xml.read<Tree>("<a  x = '1' ><b></b ></a >", interop).value();
    BOOST_TEST(interop_written(tree) == "<a x=\"1\"><b/></a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(adjacent_pieces_write_as_one_text, Tree, documents) {
    auto const tree =
        bq::make_tree<Tree>({{"a", {{bq::append("#"sv), "x"}, {bq::append("#"sv), "y"}}}});
    BOOST_TEST(interop_written(tree) == "<a>xy</a>");
    BOOST_TEST((bq::xml.read<Tree>(interop_written(tree), interop).value() == leaf<Tree>("xy")));
}

// Spec "Interop Profile: Writing": XML attribute values are quoted with `"`, or with `'` when the
// value holds `"`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_value_with_a_double_quote_is_single_quoted, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{"@", {{"x", "say \"hi\""}, {"y", "it's"}}}}}});
    BOOST_TEST(interop_written(tree) == "<a x='say \"hi\"' y=\"it's\"/>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(an_empty_attribute_entry_writes_no_attributes, Tree, documents) {
    Tree tree;
    tree.children().emplace_back("a"sv).second.children().emplace_back("@"sv);
    BOOST_TEST(interop_written(tree) == "<a/>");
}

// Spec "Layout": Interop root Entries each on their own line; no layout inside mixed content.
BOOST_AUTO_TEST_CASE_TEMPLATE(indent_puts_root_entries_and_children_on_lines, Tree, documents) {
    auto const tree = bq::make_tree<Tree>(
        {{"!DOCTYPE", " a"},
         {"a", {{"@", {{"x", "1"}}}, {"b", {{"c", "t"}}}, {"d", {{"#", "x"}, {"e", ""}}}}}});
    BOOST_TEST(interop_written(tree, indented) ==
               "<!DOCTYPE a>\n<a x=\"1\">\n  <b>\n    <c>t</c>\n  </b>\n  <d>x<e/></d>\n</a>");
    BOOST_TEST(interop_written(tree) == "<!DOCTYPE a><a x=\"1\"><b><c>t</c></b><d>x<e/></d></a>");
}

// Spec "Interop Profile: Writing": the Document-root checks.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_document_root_holds_exactly_one_element, Tree, documents) {
    auto const two = bq::make_tree<Tree>({{"a", ""}, {"b", ""}});
    BOOST_TEST(write_fails(two, write_errc::invalid_value, 4, child(two, 1)));
    auto const none = bq::make_tree<Tree>({{"#", " "}});
    BOOST_TEST(write_fails(none, write_errc::invalid_value, 1, none));
    Tree const empty;
    BOOST_TEST(write_fails(empty, write_errc::invalid_value, 0, empty));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(the_document_root_has_no_payload, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{bq::self, "x"}, {"a", ""}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, tree));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(root_text_is_whitespace_only, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", ""}, {"#", "\n x"}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 4, child(tree, 1)));
    auto const ill_formed = bq::make_tree<Tree>({{"a", ""}, {"#", " \xFF"}});
    BOOST_TEST(write_fails(ill_formed, write_errc::invalid_text, 4, child(ill_formed, 1)));
    auto const kept =
        bq::make_tree<Tree>({{bq::append("#"sv), "\n"}, {"a", ""}, {bq::append("#"sv), "\t\r\n"}});
    BOOST_TEST(interop_written(kept) == "\n<a/>\t\r\n");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(one_doctype_before_the_root_element, Tree, documents) {
    auto const after = bq::make_tree<Tree>({{"a", ""}, {"!DOCTYPE", " a"}});
    BOOST_TEST(write_fails(after, write_errc::invalid_value, 4, child(after, 1)));
    auto const twice = bq::make_tree<Tree>(
        {{bq::append("!DOCTYPE"sv), " a"}, {bq::append("!DOCTYPE"sv), " a"}, {"a", ""}});
    BOOST_TEST(write_fails(twice, write_errc::invalid_value, 12, child(twice, 1)));
    auto const below = bq::make_tree<Tree>({{"a", {{"!DOCTYPE", " a"}}}});
    BOOST_TEST(write_fails(below, write_errc::invalid_value, 0, child(child(below, 0), 0)));
}

// Spec "Interop Profile: Writing": names and other Keys.
BOOST_AUTO_TEST_CASE_TEMPLATE(keys_that_are_not_names_fail, Tree, documents) {
    auto const annotation = bq::make_tree<Tree>({{"a", {{"$bq:t", "int"}}}});
    BOOST_TEST(
        write_fails(annotation, write_errc::invalid_value, 0, child(child(annotation, 0), 0)));
    auto const root_key = bq::make_tree<Tree>({{"1a", ""}});
    BOOST_TEST(write_fails(root_key, write_errc::invalid_value, 0, child(root_key, 0)));
    auto const attribute = bq::make_tree<Tree>({{"a", {{"@", {{"x y", "1"}}}}}});
    BOOST_TEST(write_fails(attribute, write_errc::invalid_value, 0,
                           child(child(child(attribute, 0), 0), 0)));
    auto const ill_formed = bq::make_tree<Tree>({{"a", {{"\xC3", ""}}}});
    BOOST_TEST(
        write_fails(ill_formed, write_errc::invalid_text, 0, child(child(ill_formed, 0), 0)));
    BOOST_TEST(interop_written(bq::make_tree<Tree>({{"bq:root", {{"a:b:c", ""}}}})) ==
               "<bq:root><a:b:c/></bq:root>");
}

// Spec "Interop Profile: Writing": element shape.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_an_element_child_fails, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"b", ""}}}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(tree, 0)));
    auto const with_attributes =
        bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"@", {{"y", "1"}}}}}});
    BOOST_TEST(interop_written(with_attributes) == "<a y=\"1\">x</a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(attributes_are_the_first_child_with_unique_leaf_names, Tree,
                              documents) {
    auto const late = bq::make_tree<Tree>({{"a", {{"b", ""}, {"@", {{"x", "1"}}}}}});
    BOOST_TEST(write_fails(late, write_errc::invalid_value, 0, child(child(late, 0), 1)));
    auto const with_payload = bq::make_tree<Tree>({{"a", {{"@", {{bq::self, "p"}, {"x", "1"}}}}}});
    BOOST_TEST(
        write_fails(with_payload, write_errc::invalid_value, 0, child(child(with_payload, 0), 0)));
    auto const repeated =
        bq::make_tree<Tree>({{"a", {{"@", {{bq::append("x"sv), "1"}, {bq::append("x"sv), "2"}}}}}});
    BOOST_TEST(write_fails(repeated, write_errc::invalid_value, 0,
                           child(child(child(repeated, 0), 0), 1)));
    auto const nested = bq::make_tree<Tree>({{"a", {{"@", {{"x", {{"y", ""}}}}}}}});
    BOOST_TEST(
        write_fails(nested, write_errc::invalid_value, 0, child(child(child(nested, 0), 0), 0)));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_text_piece_with_children_fails, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{"#", {{"b", ""}}}, {"c", ""}}}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(child(tree, 0), 0)));
}

// Spec "Interop Profile: Writing": the raw text check.
BOOST_AUTO_TEST_CASE_TEMPLATE(text_must_be_well_formed_raw_text, Tree, documents) {
    for (auto const text : {"a<b"sv, "&x"sv, "a&;"sv, "&#;"sv, "&#x;"sv, "&#0;"sv, "&#xD800;"sv,
                            "&#x110000;"sv, "&#12a;"sv, "&#xG;"sv, "]]>"sv, "<![CDATA[x"sv,
                            "<![CDATA[x]]>]]>"sv, "\x01"sv, "\xEF\xBF\xBE"sv}) {
        BOOST_TEST_CONTEXT(text) {
            auto const tree = leaf<Tree>(text);
            BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(tree, 0)));
        }
    }
    for (auto const text : {"\xC3"sv, "\xED\xA0\x80"sv, "<![CDATA[\xFF]]>"sv}) {
        BOOST_TEST_CONTEXT(text) {
            auto const tree = leaf<Tree>(text);
            BOOST_TEST(write_fails(tree, write_errc::invalid_text, 0, child(tree, 0)));
        }
    }
    auto const piece = bq::make_tree<Tree>({{"a", {{"#", "x<"}, {"b", ""}}}});
    BOOST_TEST(write_fails(piece, write_errc::invalid_value, 0, child(child(piece, 0), 0)));
    BOOST_TEST(interop_written(leaf<Tree>("&a:b;&#1114111;&#x10FFFF;<![CDATA[<&]>]]>>\t")) ==
               "<a>&a:b;&#1114111;&#x10FFFF;<![CDATA[<&]>]]>>\t</a>");
}

// Spec "Interop Profile: Writing": XML attribute values.
BOOST_AUTO_TEST_CASE_TEMPLATE(attribute_values_must_be_well_formed, Tree, documents) {
    for (auto const value : {"a<b"sv, "&x"sv, "&#0;"sv, "\x01"sv, "'\""sv}) {
        BOOST_TEST_CONTEXT(value) {
            auto const tree = bq::make_tree<Tree>({{"a", {{"@", {{"x", value}}}}}});
            BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0,
                                   child(child(child(tree, 0), 0), 0)));
        }
    }
    auto const ill_formed = bq::make_tree<Tree>({{"a", {{"@", {{"x", "\xFF"}}}}}});
    BOOST_TEST(write_fails(ill_formed, write_errc::invalid_text, 0,
                           child(child(child(ill_formed, 0), 0), 0)));
    BOOST_TEST(interop_written(bq::make_tree<Tree>({{"a", {{"@", {{"x", "]]>&e;>\t"}}}}}})) ==
               "<a x=\"]]>&e;>\t\"/>");
}

// Spec "Interop Profile: Writing": comments, PIs and the declaration write back byte for byte in
// the writer's normal form.
BOOST_AUTO_TEST_CASE_TEMPLATE(comments_pis_and_the_declaration_round_trip, Tree, documents) {
    BOOST_TEST(round_trips_byte_exact<Tree>(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<!--c-->"
        "<?p d e?><a>x<!-- y --><?q?>z<b/></a><!--e--><?f?>"));
}

// Spec "Interop Profile: Writing": `?xml` only as the first Entry; `!--` and `?target` anywhere.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_declaration_is_first_and_markup_is_anywhere, Tree, documents) {
    auto const late = bq::make_tree<Tree>({{"!--", "c"}, {"?xml", "version=\"1.0\""}, {"a", ""}});
    BOOST_TEST(write_fails(late, write_errc::invalid_value, 8, child(late, 1)));
    auto const below = bq::make_tree<Tree>({{"a", {{"?xml", "version=\"1.0\""}}}});
    BOOST_TEST(write_fails(below, write_errc::invalid_value, 0, child(child(below, 0), 0)));
    auto const nested = bq::make_tree<Tree>({{"?xml", {{"x", ""}}}, {"a", ""}});
    BOOST_TEST(write_fails(nested, write_errc::invalid_value, 0, child(nested, 0)));
    auto const anywhere = bq::make_tree<Tree>({{"?xml", "version='1.0'"},
                                               {"?p", ""},
                                               {"!--", "c"},
                                               {"!DOCTYPE", " a"},
                                               {"?q", "d"},
                                               {"a", ""},
                                               {"!--", "e"}});
    BOOST_TEST(interop_written(anywhere) ==
               "<?xml version='1.0'?><?p?><!--c--><!DOCTYPE a><?q d?><a/><!--e-->");
}

// Spec "Interop Profile: Writing": the `?xml` Payload pattern.
BOOST_AUTO_TEST_CASE_TEMPLATE(the_declaration_must_match_its_pattern, Tree, documents) {
    for (auto const payload :
         {"version=\"1.0\" encoding=\"ISO-8859-1\""sv, "version=\"1.0\" encoding=\"UTF-16\""sv,
          ""sv, "version=\"2.0\""sv, "version=\"1.\""sv, "version='1.0\""sv, "version = \"1.0\""sv,
          " version=\"1.0\""sv, "version=\"1.0\" "sv, "version=\"1.0\"encoding=\"UTF-8\""sv,
          "version=\"1.0\" standalone=\"maybe\""sv,
          "version=\"1.0\" standalone=\"yes\" encoding=\"UTF-8\""sv, "version=\"1.0\" x=\"1\""sv,
          "encoding=\"UTF-8\""sv}) {
        BOOST_TEST_CONTEXT(payload) {
            auto const tree = bq::make_tree<Tree>({{"?xml", payload}, {"a", ""}});
            BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(tree, 0)));
        }
    }
    auto const ill_formed = bq::make_tree<Tree>({{"?xml", "version=\"1.0\xFF\""}, {"a", ""}});
    BOOST_TEST(write_fails(ill_formed, write_errc::invalid_text, 0, child(ill_formed, 0)));
    auto const parts = bq::make_tree<Tree>(
        {{"?xml", "version='1.10'\tencoding=\"utf-8\"\n standalone='no'"}, {"a", ""}});
    BOOST_TEST(interop_written(parts) ==
               "<?xml version='1.10'\tencoding=\"utf-8\"\n standalone='no'?><a/>");
}

// Spec "Interop Profile: Writing": `!--` fails on `--` or a trailing `-`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_comment_must_be_well_formed, Tree, documents) {
    for (auto const payload : {"a--b"sv, "a-"sv, "-"sv, "\x01"sv}) {
        BOOST_TEST_CONTEXT(payload) {
            auto const tree = bq::make_tree<Tree>({{"a", {{"!--", payload}}}});
            BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(child(tree, 0), 0)));
        }
    }
    auto const ill_formed = bq::make_tree<Tree>({{"a", ""}, {"!--", "\xC3"}});
    BOOST_TEST(write_fails(ill_formed, write_errc::invalid_text, 4, child(ill_formed, 1)));
    auto const nested = bq::make_tree<Tree>({{"a", {{"!--", {{"b", ""}}}}}});
    BOOST_TEST(write_fails(nested, write_errc::invalid_value, 0, child(child(nested, 0), 0)));
    BOOST_TEST(interop_written(bq::make_tree<Tree>({{"a", {{"!--", "-a- <&>"}}}})) ==
               "<a><!---a- <&>--></a>");
}

// Spec "Interop Profile: Writing": `?target` needs a Name target other than `xml`, and data
// without `?>`.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_pi_must_be_well_formed, Tree, documents) {
    for (auto const& [key, payload] :
         {std::pair{"?p"sv, "a?>b"sv}, std::pair{"?XML"sv, ""sv}, std::pair{"?xMl"sv, "d"sv},
          std::pair{"?1a"sv, ""sv}, std::pair{"?"sv, ""sv}, std::pair{"?a b"sv, ""sv},
          std::pair{"?p"sv, "\x01"sv}}) {
        BOOST_TEST_CONTEXT(key << " " << payload) {
            Tree tree;
            tree.children()
                .emplace_back("a"sv)
                .second.children()
                .emplace_back(key)
                .second.payload()
                .assign_range(std::as_bytes(std::span(payload)));
            BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(child(tree, 0), 0)));
        }
    }
    auto const ill_formed = bq::make_tree<Tree>({{"a", {{"?p", "\xFF"}}}});
    BOOST_TEST(
        write_fails(ill_formed, write_errc::invalid_text, 0, child(child(ill_formed, 0), 0)));
    auto const target = bq::make_tree<Tree>({{"a", {{"?\xFF", ""}}}});
    BOOST_TEST(write_fails(target, write_errc::invalid_text, 0, child(child(target, 0), 0)));
    BOOST_TEST(interop_written(bq::make_tree<Tree>({{"a", {{"?xml-stylesheet", "href='s' ?"}}}})) ==
               "<a><?xml-stylesheet href='s' ?"
               "?></a>");
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_payload_beside_a_comment_fails, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{bq::self, "x"}, {"!--", "c"}}}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 0, child(tree, 0)));
}

// Spec "Layout": comments and PIs each on their own line, except in mixed content.
BOOST_AUTO_TEST_CASE_TEMPLATE(indent_puts_comments_and_pis_on_lines, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"?xml", "version=\"1.0\""},
                                           {"!--", "c"},
                                           {"a", {{"?p", "d"}, {"b", {{"!--", "e"}}}}},
                                           {"?q", ""}});
    BOOST_TEST(interop_written(tree, indented) ==
               "<?xml version=\"1.0\"?>\n<!--c-->\n<a>\n  <?p d?>\n  <b>\n    <!--e-->\n  </b>\n"
               "</a>\n<?q?>");
    auto const mixed = bq::make_tree<Tree>({{"a", {{"#", "x"}, {"!--", "c"}}}});
    BOOST_TEST(interop_written(mixed, indented) == "<a>x<!--c--></a>");
}

// Spec "Layout": an Interop read with `whitespace = drop`, written with `indent` 2, pretty-prints.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_whitespace_drop_read_pretty_prints, Tree, documents) {
    auto const tree =
        bq::xml
            .read<Tree>("<?xml version='1.0'?>  <!--c--> <a x='1'>\n <b> <c>t</c></b>\n"
                        "<?p?>  <d> </d></a>\n",
                        interop, {.whitespace = bq::format::xml::whitespace::drop})
            .value();
    BOOST_TEST(interop_written(tree, indented) ==
               "<?xml version=\"1.0\"?>\n<!--c-->\n<a x=\"1\">\n  <b>\n    <c>t</c>\n  </b>\n"
               "  <?p?>\n  <d> </d>\n</a>");
}

// Spec "Interop Profile: Writing": the offset is the bytes written before the failing Entry.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_failure_reports_the_bytes_written, Tree, documents) {
    auto const tree = bq::make_tree<Tree>({{"a", {{"b", "x"}, {"c", "<"}}}});
    BOOST_TEST(write_fails(tree, write_errc::invalid_value, 11, child(child(tree, 0), 1)));
}

BOOST_AUTO_TEST_SUITE_END()
