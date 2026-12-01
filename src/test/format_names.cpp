#if BQ_FORMAT_BSON
#include <bq/format/bson.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor.hpp>
#endif
#if BQ_FORMAT_CSV
#include <bq/format/csv.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif
#if BQ_FORMAT_TOML
#include <bq/format/toml.hpp>
#endif
#if BQ_FORMAT_UBJSON
#include <bq/format/ubjson.hpp>
#endif
#if BQ_FORMAT_UE_INI
#include <bq/format/ue_ini.hpp>
#endif
#if BQ_FORMAT_XML
#include <bq/format/xml.hpp>
#endif
#if BQ_FORMAT_YAML
#include <bq/format/yaml.hpp>
#endif

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <vector>

namespace {

using namespace std::string_view_literals;

template <auto const& Format>
std::vector<std::string_view> extensions_of() {
    return {Format.extensions.begin(), Format.extensions.end()};
}

} // namespace

BOOST_AUTO_TEST_SUITE(format_names)

#if BQ_FORMAT_BSON
BOOST_AUTO_TEST_CASE(bson_names_itself_and_its_extensions) {
    BOOST_TEST(bq::bson.name == "bson"sv);
    BOOST_TEST(extensions_of<bq::bson>() == (std::vector{"bson"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_CBOR
BOOST_AUTO_TEST_CASE(cbor_names_itself_and_its_extensions) {
    BOOST_TEST(bq::cbor.name == "cbor"sv);
    BOOST_TEST(extensions_of<bq::cbor>() == (std::vector{"cbor"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_CSV
BOOST_AUTO_TEST_CASE(csv_names_itself_and_its_extensions) {
    BOOST_TEST(bq::csv.name == "csv"sv);
    BOOST_TEST(extensions_of<bq::csv>() == (std::vector{"csv"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(json_names_itself_and_its_extensions) {
    BOOST_TEST(bq::json.name == "json"sv);
    BOOST_TEST(extensions_of<bq::json>() == (std::vector{"json"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_MSGPACK
BOOST_AUTO_TEST_CASE(msgpack_names_itself_and_its_extensions) {
    BOOST_TEST(bq::msgpack.name == "msgpack"sv);
    BOOST_TEST(extensions_of<bq::msgpack>() == (std::vector{"msgpack"sv, "mpk"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_TOML
BOOST_AUTO_TEST_CASE(toml_names_itself_and_its_extensions) {
    BOOST_TEST(bq::toml.name == "toml"sv);
    BOOST_TEST(extensions_of<bq::toml>() == (std::vector{"toml"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_UBJSON
BOOST_AUTO_TEST_CASE(ubjson_names_itself_and_its_extensions) {
    BOOST_TEST(bq::ubjson.name == "ubjson"sv);
    BOOST_TEST(extensions_of<bq::ubjson>() == (std::vector{"ubj"sv, "ubjson"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_UE_INI
BOOST_AUTO_TEST_CASE(ue_ini_names_itself_and_its_extensions) {
    BOOST_TEST(bq::ue_ini.name == "ue_ini"sv);
    BOOST_TEST(extensions_of<bq::ue_ini>() == (std::vector{"ini"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_XML
BOOST_AUTO_TEST_CASE(xml_names_itself_and_its_extensions) {
    BOOST_TEST(bq::xml.name == "xml"sv);
    BOOST_TEST(extensions_of<bq::xml>() == (std::vector{"xml"sv}),
               boost::test_tools::per_element());
}
#endif

#if BQ_FORMAT_YAML
BOOST_AUTO_TEST_CASE(yaml_names_itself_and_its_extensions) {
    BOOST_TEST(bq::yaml.name == "yaml"sv);
    BOOST_TEST(extensions_of<bq::yaml>() == (std::vector{"yaml"sv, "yml"sv}),
               boost::test_tools::per_element());
}
#endif

BOOST_AUTO_TEST_SUITE_END()
