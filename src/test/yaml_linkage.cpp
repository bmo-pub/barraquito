#include <bq/doc.hpp>
#include <bq/format/yaml.hpp>
#include <bq/make_tree.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>

#if defined(RYML_SINGLE_HEADER_AMALGAMATED_HPP_) || defined(RYML_VERSION) || defined(c4) ||     \
    defined(ryml)
static_assert(false, "a yaml header includes rapidyaml");
#endif

// A program that links its own rapidyaml next to the YAML Format. A duplicate symbol fails the
// link, a wrong binding fails the checks below.
namespace c4 {

char const* version() {
    return "the program's c4core";
}

int version_major() {
    return -1;
}

namespace yml {

int version_major() {
    return -2;
}

} // namespace yml

} // namespace c4

BOOST_AUTO_TEST_SUITE(yaml_linkage)

BOOST_AUTO_TEST_CASE(the_program_and_the_yaml_format_each_get_their_own_rapidyaml) {
    BOOST_TEST(std::string_view(c4::version()) == "the program's c4core");
    BOOST_TEST(c4::version_major() == -1);
    BOOST_TEST(c4::yml::version_major() == -2);

    auto const read = bq::yaml.read("a:\n  b: text\n");
    BOOST_TEST((read == bq::make_doc({{"a", bq::make_doc({{"b", "text"}})}})));
}

BOOST_AUTO_TEST_SUITE_END()
