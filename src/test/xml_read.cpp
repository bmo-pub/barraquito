#include <bq/doc.hpp>
#include <bq/format/xml.hpp>
#include <bq/make_tree.hpp>

#include "support.hpp"
#include "xml_support.hpp"

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace std::string_view_literals;

using bq::format::xml::read_errc;
using bq::test::documents;
using bq::test::xml::chunk_size_scope;
using bq::test::xml::fails_at;
using bq::test::xml::reads_as;
using bq::test::xml::round_trips;

constexpr auto interop = bq::profile::interop;

using my_tree = bq::assoc_tree<
    std::string,
    bq::flexarray<std::byte, bq::test::sensor_blob, bq::test::misaligned_allocator<std::byte>>,
    std::hash<std::string>, std::equal_to<std::string>, std::allocator<void>, std::vector>;

std::string billion_laughs() {
    std::string text = "<!DOCTYPE lolz [\n<!ENTITY lol0 \"lol\">\n";
    for (int level = 1; level <= 9; ++level) {
        text += "<!ENTITY lol" + std::to_string(level) + " \"";
        for (int i = 0; i < 10; ++i) {
            text += "&lol" + std::to_string(level - 1) + ";";
        }
        text += "\">\n";
    }
    return text + "]>\n<lolz>&lol9;</lolz>";
}

std::string nested(std::size_t depth) {
    std::string text;
    for (std::size_t i = 0; i < depth; ++i) {
        text += "<a>";
    }
    for (std::size_t i = 0; i < depth; ++i) {
        text += "</a>";
    }
    return text;
}

template <class Tree>
Tree nested_tree(std::size_t depth) {
    Tree root;
    Tree* at = &root;
    for (std::size_t i = 0; i < depth; ++i) {
        at = &at->children().emplace_back("a"sv).second;
    }
    return root;
}

} // namespace

BOOST_AUTO_TEST_SUITE(xml_read)

// Spec "Public API": input ranges.
BOOST_AUTO_TEST_CASE(a_string_literal_reads) {
    BOOST_TEST((bq::xml.read("<a/>").value() == bq::make_doc({{"a", ""}})));
}

BOOST_AUTO_TEST_CASE(a_character_array_without_a_trailing_nul_loses_nothing) {
    char const text[] = {'<', 'a', '>', 'x', '<', '/', 'a', '>'};
    BOOST_TEST((bq::xml.read(text).value() == bq::make_doc({{"a", "x"}})));
}

BOOST_AUTO_TEST_CASE(other_contiguous_ranges_read) {
    std::string const text = "<a>x</a>";
    std::vector<char> const bytes(text.begin(), text.end());
    auto const expected = bq::make_doc({{"a", "x"}});
    BOOST_TEST((bq::xml.read(text).value() == expected));
    BOOST_TEST((bq::xml.read(std::span<char const>(bytes)).value() == expected));
    BOOST_TEST((bq::xml.read(std::string_view(text)).value() == expected));
}

// Spec "Public API": UTF-16 holds zero bytes, so only a final '\0' is dropped.
BOOST_AUTO_TEST_CASE(utf16_input_in_a_character_array_reads) {
    char const little_endian[] = "<\0a\0>\0x\0<\0/\0a\0>\0";
    char const big_endian[] = "\0<\0a\0>\0x\0<\0/\0a\0>";
    BOOST_TEST((bq::xml.read(little_endian).value() == bq::make_doc({{"a", "x"}})));
    BOOST_TEST((bq::xml.read(big_endian).value() == bq::make_doc({{"a", "x"}})));
}

BOOST_AUTO_TEST_CASE(the_tree_type_is_the_first_template_argument) {
    auto const result = bq::xml.read<my_tree>("<a>x</a>"sv);
    static_assert(std::same_as<decltype(result)::value_type, my_tree>);
    BOOST_TEST((result.value() == bq::make_tree<my_tree>({{"a", "x"}})));
}

BOOST_AUTO_TEST_CASE(the_allocator_constructs_the_root_and_reaches_every_entry) {
    auto const text = "<element x='a value too long for the inline buffer of the tree'>"
                      "text too long for the inline buffer of the tree</element>"sv;
    bq::test::counting_resource counting;
    std::pmr::monotonic_buffer_resource arena(&counting);
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    std::optional<bq::pmr::doc> result;
    result = bq::xml.read<bq::pmr::doc>(text, {}, allocator).value();
    BOOST_TEST(!counting.allocations.empty());
    BOOST_TEST(result->get_allocator().resource() == &arena);
    auto const& [key, element] = *result->children().begin();
    BOOST_TEST(key.get_allocator().resource() == &arena);
    BOOST_TEST(element.get_allocator().resource() == &arena);
    auto const& attribute = element.children().begin()->second.children().begin()->second;
    BOOST_TEST(attribute.get_allocator().resource() == &arena);
    BOOST_TEST((*result ==
                bq::make_tree<bq::pmr::doc>(
                    {{"element",
                      {{bq::self, "text too long for the inline buffer of the tree"},
                       {"@", {{"x", "a value too long for the inline buffer of the tree"}}}}}})));
}

// Spec "Public API": only allocator exceptions propagate (through Expat's C frames).
BOOST_AUTO_TEST_CASE(an_allocator_exception_propagates) {
    auto const text = "<a>a payload too long for the inline buffer of the tree</a>"sv;
    bq::test::switchable_resource failing(true);
    std::pmr::polymorphic_allocator<> const allocator(&failing);
    BOOST_CHECK_THROW((void)bq::xml.read<bq::pmr::doc>(text, {}, allocator), std::bad_alloc);
}

BOOST_AUTO_TEST_CASE(every_allocator_overload_reads) {
    std::pmr::monotonic_buffer_resource arena;
    std::pmr::polymorphic_allocator<> const allocator(&arena);
    auto const expected = bq::make_tree<bq::pmr::doc>({{"a", "x"}});
    auto const text = "<a>x</a>"sv;
    for (auto const& result : {bq::xml.read<bq::pmr::doc>(text, allocator),
                               bq::xml.read<bq::pmr::doc>(text, {}, allocator),
                               bq::xml.read<bq::pmr::doc>(text, bq::profile::native, allocator),
                               bq::xml.read<bq::pmr::doc>(text, bq::profile::native, {}, allocator),
                               bq::xml.read<bq::pmr::doc>(text, interop, allocator),
                               bq::xml.read<bq::pmr::doc>(text, interop, {}, allocator)}) {
        BOOST_TEST_REQUIRE(result.has_value());
        BOOST_TEST((*result == expected));
        BOOST_TEST(result->get_allocator().resource() == &arena);
    }
}

// Spec "Reading": element shape.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_element_with_no_child_elements_has_its_text_as_its_payload, Tree,
                              documents) {
    BOOST_TEST(reads_as("<a>text</a>", bq::make_tree<Tree>({{"a", "text"}})));
    BOOST_TEST(reads_as("<a> \n </a>", bq::make_tree<Tree>({{"a", " \n "}})));
    BOOST_TEST(reads_as("<a></a>", bq::make_tree<Tree>({{"a", ""}})));
    BOOST_TEST(reads_as("<a/>", bq::make_tree<Tree>({{"a", ""}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(xml_attributes_are_the_first_child_in_input_order, Tree, documents) {
    BOOST_TEST(reads_as(
        "<a z='1' b=\"2\">t<c/></a>",
        bq::make_tree<Tree>({{"a", {{"@", {{"z", "1"}, {"b", "2"}}}, {"#", "t"}, {"c", ""}}}})));
    BOOST_TEST(reads_as("<a x=''/>", bq::make_tree<Tree>({{"a", {{"@", {{"x", ""}}}}}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(nested_elements_are_children, Tree, documents) {
    BOOST_TEST(reads_as("<a>\n  <b>1</b>\n  <c><d/></c>\n</a>",
                        bq::make_tree<Tree>({{"a", {{"b", "1"}, {"c", {{"d", ""}}}}}})));
}

// Spec "Reading": repeated names in order.
BOOST_AUTO_TEST_CASE_TEMPLATE(repeated_names_read_in_input_order, Tree, documents) {
    BOOST_TEST(
        reads_as("<r><k>1</k><j/><k>2</k></r>",
                 bq::make_tree<Tree>(
                     {{"r", {{bq::append("k"sv), "1"}, {"j", ""}, {bq::append("k"sv), "2"}}}})));
}

// Spec "Native Profile": mixed content, pieces not trimmed, whitespace-only pieces dropped.
BOOST_AUTO_TEST_CASE_TEMPLATE(text_beside_child_elements_reads_as_pieces, Tree, documents) {
    BOOST_TEST(reads_as(
        "<a>w1<b/> w3 </a>",
        bq::make_tree<Tree>(
            {{"a", {{bq::append("#"sv), "w1"}, {"b", ""}, {bq::append("#"sv), " w3 "}}}})));
    BOOST_TEST(
        reads_as("<a> <b/> <c/>\n</a>", bq::make_tree<Tree>({{"a", {{"b", ""}, {"c", ""}}}})));
}

// Spec "Native Profile": whitespace outside the root element is skipped.
BOOST_AUTO_TEST_CASE_TEMPLATE(whitespace_around_the_root_element_is_skipped, Tree, documents) {
    BOOST_TEST(reads_as(" \n<a>x</a>\r\n ", bq::make_tree<Tree>({{"a", "x"}})));
}

// Spec "Reading": plain mode.
BOOST_AUTO_TEST_CASE_TEMPLATE(prefixed_names_read_as_written, Tree, documents) {
    BOOST_TEST(
        reads_as("<a:b:c u:x='1'/>", bq::make_tree<Tree>({{"a:b:c", {{"@", {{"u:x", "1"}}}}}})));
    BOOST_TEST(reads_as("<p:a xmlns:q='urn:q'/>",
                        bq::make_tree<Tree>({{"p:a", {{"@", {{"xmlns:q", "urn:q"}}}}}})));
}

// Expat tests/basic_tests.c (MIT), test_bom_utf8.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_utf8_byte_order_mark_is_skipped, Tree, documents) {
    BOOST_TEST(reads_as("\xEF\xBB\xBF<e/>", bq::make_tree<Tree>({{"e", ""}})));
}

// Expat tests/basic_tests.c (MIT), test_utf16.
BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_big_endian_input_reads_as_utf8, Tree, documents) {
    char const text[] = "\000<\000?\000x\000m\000\154\000 \000v\000e\000r\000s\000i\000o"
                        "\000n\000=\000'\000\061\000.\000\060\000'\000 \000e\000n\000c\000o"
                        "\000d\000i\000n\000g\000=\000'\000U\000T\000F\000-\000\061\000\066"
                        "\000'\000?\000>\000\n"
                        "\000<\000d\000o\000c\000 \000a\000=\000'\000\061\000\062\000\063\000'\000>"
                        "\000s\000o\000m\000e\000 \xff\x21\000 \000t\000e\000x\000t\000"
                        "<\000/\000d\000o\000c\000>";
    auto const expected = bq::make_tree<Tree>(
        {{"doc", {{bq::self, "some \xEF\xBC\xA1 text"}, {"@", {{"a", "123"}}}}}});
    BOOST_TEST((bq::xml.read<Tree>(text).value() == expected));
}

// Expat tests/basic_tests.c (MIT), test_utf16_le_epilog_newline.
BOOST_AUTO_TEST_CASE_TEMPLATE(utf16_little_endian_input_with_a_byte_order_mark_reads, Tree,
                              documents) {
    char const text[] = "\xFF\xFE<\000e\000/\000>\000\r\000\n\000\r\000\n\000";
    BOOST_TEST((bq::xml.read<Tree>(text).value() == bq::make_tree<Tree>({{"e", ""}})));
}

// Expat tests/basic_tests.c (MIT), test_latin1_umlauts.
BOOST_AUTO_TEST_CASE_TEMPLATE(iso_8859_1_input_reads_as_utf8, Tree, documents) {
    auto const text = "<?xml version='1.0' encoding='iso-8859-1'?>\n"
                      "<e a='\xE4 \xF6 \xFC &#228; &#246; &#252; &#x00E4; &#x0F6; &#xFC; >'\n"
                      "  >\xE4 \xF6 \xFC &#228; &#246; &#252; &#x00E4; &#x0F6; &#xFC; ></e>"sv;
    auto const umlauts = "\xC3\xA4 \xC3\xB6 \xC3\xBC \xC3\xA4 \xC3\xB6 \xC3\xBC "
                         "\xC3\xA4 \xC3\xB6 \xC3\xBC >"sv;
    BOOST_TEST(reads_as(
        text, bq::make_tree<Tree>({{"e", {{bq::self, umlauts}, {"@", {{"a", umlauts}}}}}})));
}

// Spec "Reading": the Expat error table, one case per row.
BOOST_AUTO_TEST_CASE_TEMPLATE(ill_formed_utf8_is_invalid_text, Tree, documents) {
    // Expat tests/basic_tests.c (MIT), test_illegal_utf8.
    BOOST_TEST(fails_at<Tree>("<e>\x80"
                              "cd</e>",
                              read_errc::invalid_text, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("<e\xFF/>", read_errc::invalid_text, 2, 1, 3));
    BOOST_TEST(fails_at<Tree>("<e>\xC3", read_errc::invalid_text, 3, 1, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(a_control_character_in_utf8_is_syntax, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<e>\x01</e>", read_errc::syntax, 3, 1, 4));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(invalid_bytes_in_other_encodings_are_syntax, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<?xml version='1.0' encoding='US-ASCII'?><e>\x80</e>",
                              read_errc::syntax, 44, 1, 45));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(truncated_input_is_unexpected_end, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("", read_errc::unexpected_end, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("<?xml version='1.0'?>", read_errc::unexpected_end, 21, 1, 22));
    BOOST_TEST(fails_at<Tree>("<a><b/>", read_errc::unexpected_end, 7, 1, 8));
    BOOST_TEST(fails_at<Tree>("<a", read_errc::unexpected_end, 0, 1, 1));
    BOOST_TEST(fails_at<Tree>("<a><![CDATA[x", read_errc::unexpected_end, 13, 1, 14));
    BOOST_TEST(fails_at<Tree>("\xFF\xFE<\0a\0/\0>"sv, read_errc::unexpected_end, 2, 1, 2));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(unknown_and_wrong_encodings_are_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<?xml version='1.0' encoding='EBCDIC'?><a/>",
                              read_errc::unsupported_encoding, 30, 1, 31));
    // Expat tests/basic_tests.c (MIT), test_not_utf16.
    BOOST_TEST(fails_at<Tree>("<?xml version='1.0' encoding='utf-16'?><doc>Hi</doc>",
                              read_errc::unsupported_encoding, 30, 1, 31));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(billion_laughs_is_rejected_by_the_amplification_guard, Tree,
                              documents) {
    auto const result = bq::xml.read<Tree>(billion_laughs());
    BOOST_TEST_REQUIRE(!result.has_value());
    BOOST_TEST((result.error().code == read_errc::entity_limit));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(other_expat_errors_are_syntax, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<a>&e;</a>", read_errc::syntax, 3, 1, 4));
    BOOST_TEST(fails_at<Tree>("<a x='1' x='2'/>", read_errc::syntax, 9, 1, 10));
    BOOST_TEST(fails_at<Tree>("<a/><b/>", read_errc::syntax, 4, 1, 5));
    BOOST_TEST(fails_at<Tree>("<a/>x", read_errc::syntax, 4, 1, 5));
}

// Spec "Reading": limits.
BOOST_AUTO_TEST_CASE_TEMPLATE(max_depth_counts_nested_elements, Tree, documents) {
    for (auto const profile_is_native : {true, false}) {
        BOOST_TEST_CONTEXT(profile_is_native) {
            auto const read = [&](std::string_view text, bq::format::xml::read_options options) {
                return profile_is_native ? bq::xml.read<Tree>(text, options)
                                         : bq::xml.read<Tree>(text, interop, options);
            };
            BOOST_TEST((read(nested(3), {.max_depth = 3}).value() == nested_tree<Tree>(3)));
            auto const failed = read(nested(4), {.max_depth = 3});
            BOOST_TEST_REQUIRE(!failed.has_value());
            BOOST_TEST((failed.error() ==
                        bq::format::xml::read_error{{read_errc::depth_limit, 9}, 1, 10}));
        }
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(max_entries_counts_elements_attributes_and_pieces, Tree, documents) {
    // Entries: root 1, a 2, @ 3, x 4, y 5, # 6, b 7, # 8.
    auto const text = "<a x='1' y='2'>t<b/>u</a>"sv;
    for (auto const profile_is_native : {true, false}) {
        BOOST_TEST_CONTEXT(profile_is_native) {
            auto const read = [&](bq::format::xml::read_options options) {
                return profile_is_native ? bq::xml.read<Tree>(text, options)
                                         : bq::xml.read<Tree>(text, interop, options);
            };
            BOOST_TEST(read({.max_entries = 8}).has_value());
            for (auto const& [limit, offset] :
                 {std::pair<std::size_t, std::size_t>{7, 21}, {6, 16}, {5, 16}, {4, 0}, {1, 0}}) {
                BOOST_TEST_CONTEXT(limit) {
                    auto const failed = read({.max_entries = limit});
                    BOOST_TEST_REQUIRE(!failed.has_value());
                    BOOST_TEST(
                        (failed.error() == bq::format::xml::read_error{
                                               {read_errc::entry_limit, offset}, 1, offset + 1}));
                }
            }
        }
    }
}

// Spec "Native Profile": internal entities are expanded, also when they hold markup.
BOOST_AUTO_TEST_CASE_TEMPLATE(internal_entities_are_expanded, Tree, documents) {
    BOOST_TEST(reads_as("<!DOCTYPE a [<!ENTITY t 'x&#38;#38;y'><!ENTITY m 'm<b>i</b>'>]>"
                        "<a v='&t;'>1&t;2&m;3</a>",
                        bq::make_tree<Tree>({{"a",
                                              {{"@", {{"v", "x&y"}}},
                                               {bq::append("#"sv), "1x&y2m"},
                                               {"b", "i"},
                                               {bq::append("#"sv), "3"}}}})));
}

// Expat tests/basic_tests.c (MIT), test_duplicate_cdata_attribute_multiple_attlistdecl.
BOOST_AUTO_TEST_CASE_TEMPLATE(attlist_defaults_are_added, Tree, documents) {
    BOOST_TEST(reads_as("<!DOCTYPE doc [\n"
                        "  <!ATTLIST doc attribute CDATA 'expected'>\n"
                        "  <!ATTLIST doc attribute CDATA 'ignored'>\n"
                        "]>\n"
                        "<doc/>\n",
                        bq::make_tree<Tree>({{"doc", {{"@", {{"attribute", "expected"}}}}}})));
}

// Spec "Native Profile": defaults follow the specified XML attributes.
BOOST_AUTO_TEST_CASE_TEMPLATE(attlist_defaults_follow_the_specified_attributes, Tree, documents) {
    BOOST_TEST(reads_as("<!DOCTYPE a [<!ATTLIST a d CDATA 'v' x CDATA #IMPLIED>]><a x='1'/>",
                        bq::make_tree<Tree>({{"a", {{"@", {{"x", "1"}, {"d", "v"}}}}}})));
}

// Expat tests/basic_tests.c (MIT), test_ext_entity_set_encoding.
BOOST_AUTO_TEST_CASE_TEMPLATE(an_external_entity_reference_is_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<!DOCTYPE doc [\n"
                              "  <!ENTITY en SYSTEM 'http://example.org/dummy.ent'>\n"
                              "]>\n"
                              "<doc>&en;</doc>",
                              read_errc::unsupported_entity, 77, 4, 6));
}

// Expat tests/basic_tests.c (MIT), test_wfc_undeclared_entity_with_external_subset.
BOOST_AUTO_TEST_CASE_TEMPLATE(a_skipped_entity_is_unsupported, Tree, documents) {
    BOOST_TEST(fails_at<Tree>("<?xml version='1.0' encoding='us-ascii'?>\n"
                              "<!DOCTYPE doc SYSTEM 'foo'>\n"
                              "<doc>&entity;</doc>",
                              read_errc::unsupported_entity, 75, 3, 6));
}

// Spec "Native Profile": the DOCTYPE, comments, PIs and the declaration are skipped, and text
// split only by them or by CDATA sections is one piece.
BOOST_AUTO_TEST_CASE_TEMPLATE(markup_that_is_not_an_element_is_skipped, Tree, documents) {
    BOOST_TEST(reads_as("<?xml version='1.0'?>\n<!DOCTYPE a>\n<!--c--><?p d?>"
                        "<a>x<!--c-->y<?p d?>z<![CDATA[<w>]]>v<b/> <!--c--> </a><!--e--><?q?>",
                        bq::make_tree<Tree>({{"a", {{"#", "xyz<w>v"}, {"b", ""}}}})));
    BOOST_TEST(reads_as("<a>x<!--c-->y</a>", bq::make_tree<Tree>({{"a", "xy"}})));
}

// Spec "Native Profile": Markers are active only on the root element's exact declaration.
BOOST_AUTO_TEST_CASE_TEMPLATE(markers_are_data_without_the_root_declaration, Tree, documents) {
    auto const key_as_data = bq::make_tree<Tree>({{"bq:key", {{"@", {{"bq:name", "k"}}}}}});
    BOOST_TEST(reads_as("<a><bq:key bq:name='k'/></a>", bq::make_tree<Tree>({{"a", key_as_data}})));
    BOOST_TEST(reads_as("<a xmlns:bq='urn:other'><bq:key bq:name='k'/></a>",
                        bq::make_tree<Tree>({{"a",
                                              {{"@", {{"xmlns:bq", "urn:other"}}},
                                               {"bq:key", {{"@", {{"bq:name", "k"}}}}}}}})));
    BOOST_TEST(reads_as("<a><b xmlns:bq='urn:barraquito'><bq:key bq:name='k'/></b></a>",
                        bq::make_tree<Tree>({{"a",
                                              {{"b",
                                                {{"@", {{"xmlns:bq", "urn:barraquito"}}},
                                                 {"bq:key", {{"@", {{"bq:name", "k"}}}}}}}}}})));
    BOOST_TEST(reads_as("<bq:root/>", bq::make_tree<Tree>({{"bq:root", ""}})));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(fitting_markers_build_their_entries, Tree, documents) {
    BOOST_TEST(reads_as("<bq:root xmlns:bq='urn:barraquito' x='1'>\n  <a/>\n  <b/>\n</bq:root>",
                        bq::make_tree<Tree>({{"@", {{"x", "1"}}}, {"a", ""}, {"b", ""}})));
    BOOST_TEST(reads_as("<r xmlns:bq='urn:barraquito'><bq:key bq:name64='AP8=' y='2'/></r>",
                        bq::make_tree<Tree>({{"r", {{"\x00\xFF"sv, {{"@", {{"y", "2"}}}}}}}})));
    BOOST_TEST(reads_as("<r xmlns:bq='urn:barraquito' bq:enc='b64'>\n  /w\n  ==\n</r>",
                        bq::make_tree<Tree>({{"r", "\xFF"}})));
    BOOST_TEST(reads_as("<r xmlns:bq='urn:barraquito'>\n <bq:payload bq:enc='b64'>/w==</bq:payload>"
                        "\n <a/>\n</r>",
                        bq::make_tree<Tree>({{"r", {{bq::self, "\xFF"}, {"a", ""}}}})));
}

// Spec "Native Profile": a Marker that does not fit is data and writes back to the same Document.
BOOST_AUTO_TEST_CASE_TEMPLATE(markers_that_do_not_fit_read_as_data, Tree, documents) {
    auto const cases = std::vector<std::pair<std::string_view, Tree>>{
        {"<bq:x/>", bq::make_tree<Tree>({{"bq:x", ""}})},
        {"<a bq:x='1'/>", bq::make_tree<Tree>({{"a", {{"@", {{"bq:x", "1"}}}}}})},
        {"<bq:key/>", bq::make_tree<Tree>({{"bq:key", ""}})},
        {"<bq:key bq:name='k' bq:name64='aw=='/>",
         bq::make_tree<Tree>({{"bq:key", {{"@", {{"bq:name", "k"}, {"bq:name64", "aw=="}}}}}})},
        {"<bq:key bq:name64='!'/>",
         bq::make_tree<Tree>({{"bq:key", {{"@", {{"bq:name64", "!"}}}}}})},
        {"<bq:key bq:name64='AP8'/>",
         bq::make_tree<Tree>({{"bq:key", {{"@", {{"bq:name64", "AP8"}}}}}})},
        {"<a bq:enc='b64'>/w</a>",
         bq::make_tree<Tree>({{"a", {{bq::self, "/w"}, {"@", {{"bq:enc", "b64"}}}}}})},
        {"<a bq:enc='b64'>\n /w\n</a>",
         bq::make_tree<Tree>({{"a", {{bq::self, "\n /w\n"}, {"@", {{"bq:enc", "b64"}}}}}})},
        {"<a bq:enc='hex'>ff</a>",
         bq::make_tree<Tree>({{"a", {{bq::self, "ff"}, {"@", {{"bq:enc", "hex"}}}}}})},
        {"<a bq:enc='b64'><b/></a>",
         bq::make_tree<Tree>({{"a", {{"@", {{"bq:enc", "b64"}}}, {"b", ""}}}})},
        {"<a x='1' bq:enc='b64'>!!</a>",
         bq::make_tree<Tree>({{"a", {{bq::self, "!!"}, {"@", {{"x", "1"}, {"bq:enc", "b64"}}}}}})},
        {"<a><b/><bq:payload>p</bq:payload></a>",
         bq::make_tree<Tree>({{"a", {{"b", ""}, {"bq:payload", "p"}}}})},
        {"<a><bq:payload x='1'>p</bq:payload><b/></a>",
         bq::make_tree<Tree>(
             {{"a", {{"bq:payload", {{bq::self, "p"}, {"@", {{"x", "1"}}}}}, {"b", ""}}}})},
        {"<a><bq:payload><c/></bq:payload></a>",
         bq::make_tree<Tree>({{"a", {{"bq:payload", {{"c", ""}}}}}})},
        {"<a><bq:payload bq:enc='b64'>!</bq:payload><b/></a>",
         bq::make_tree<Tree>(
             {{"a", {{"bq:payload", {{bq::self, "!"}, {"@", {{"bq:enc", "b64"}}}}}, {"b", ""}}}})},
        {"<bq:root/>", bq::make_tree<Tree>({{"bq:root", ""}})},
        {"<a xmlns:bq='urn:barraquito'/>",
         bq::make_tree<Tree>({{"a", {{"@", {{"xmlns:bq", "urn:barraquito"}}}}}})},
    };
    for (auto const& [content, data] : cases) {
        BOOST_TEST_CONTEXT(content) {
            auto const text = "<r xmlns:bq='urn:barraquito'>" + std::string(content) + "</r>";
            auto const expected = bq::make_tree<Tree>({{"r", data}});
            BOOST_TEST(reads_as(text, expected));
            BOOST_TEST(round_trips(expected));
        }
    }
}

// Spec "Reading": `<bq:root>`, `<bq:payload>` and Marker XML attributes build no Entry.
BOOST_AUTO_TEST_CASE_TEMPLATE(markers_count_no_entries, Tree, documents) {
    auto const text =
        "<bq:root xmlns:bq='urn:barraquito'><a><bq:payload bq:enc='b64'>/w==</bq:payload>"
        "<bq:key bq:name='k'/></a></bq:root>"sv;
    BOOST_TEST(bq::xml.read<Tree>(text, {.max_entries = 3}).has_value());
    BOOST_TEST(!bq::xml.read<Tree>(text, {.max_entries = 2}).has_value());
}

// Spec "Public API": chunks; the result does not depend on where chunks end.
BOOST_AUTO_TEST_CASE_TEMPLATE(chunked_feeding_gives_the_same_document, Tree, documents) {
    auto const text = "<r a='&lt;v&#x41;'>t&amp;\xC3\xA9<![CDATA[<c>]]>\xE2\x82\xAC"
                      "<s>\xF0\x9F\x98\x80 &#233;</s>end</r>"sv;
    auto const expected = bq::xml.read<Tree>(text).value();
    BOOST_TEST((expected == bq::make_tree<Tree>({{"r",
                                                  {{"@", {{"a", "<vA"}}},
                                                   {bq::append("#"sv), "t&\xC3\xA9<c>\xE2\x82\xAC"},
                                                   {"s", "\xF0\x9F\x98\x80 \xC3\xA9"},
                                                   {bq::append("#"sv), "end"}}}})));
    for (std::size_t const size : {1, 2, 7}) {
        BOOST_TEST_CONTEXT(size) {
            chunk_size_scope const scope(size);
            BOOST_TEST((bq::xml.read<Tree>(text).value() == expected));
        }
    }
}

BOOST_AUTO_TEST_CASE(errors_keep_their_position_when_fed_in_chunks) {
    chunk_size_scope const scope(2);
    BOOST_TEST(fails_at<bq::doc>("<a>\n  <b></c>\n</a>", read_errc::syntax, 11, 2, 8));
    BOOST_TEST(fails_at<bq::doc>("<a><b/>", read_errc::unexpected_end, 7, 1, 8));
}

BOOST_AUTO_TEST_SUITE_END()
