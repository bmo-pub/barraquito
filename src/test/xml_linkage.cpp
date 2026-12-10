#include <bq/doc.hpp>
#include <bq/format/xml.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>

#if defined(XML_MAJOR_VERSION) || defined(Expat_INCLUDED)
static_assert(false, "an xml header includes expat.h");
#endif

// A program that links its own Expat next to the XML Format. A duplicate symbol fails the link, a
// wrong binding fails the checks below.
extern "C" char const* XML_ExpatVersion(void) {
    return "the program's expat";
}

extern "C" void* XML_ParserCreate(char const*) {
    return nullptr;
}

BOOST_AUTO_TEST_SUITE(xml_linkage)

BOOST_AUTO_TEST_CASE(the_program_and_the_xml_format_each_get_their_own_expat) {
    BOOST_TEST(std::string_view(XML_ExpatVersion()) == "the program's expat");
    BOOST_TEST(XML_ParserCreate(nullptr) == nullptr);

    auto const read = bq::xml.read("<a><b>text</b></a>");
    BOOST_TEST((read == bq::make_doc({{"a", bq::make_doc({{"b", "text"}})}})));
}

BOOST_AUTO_TEST_SUITE_END()
