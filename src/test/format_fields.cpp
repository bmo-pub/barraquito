#if BQ_FORMAT_BQD
#include <bq/format/bqd/detail/fields.hpp>
#endif
#if BQ_FORMAT_BSON
#include <bq/format/bson/detail/fields.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor/detail/fields.hpp>
#endif
#if BQ_FORMAT_CSV
#include <bq/format/csv/detail/fields.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json/detail/fields.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack/detail/fields.hpp>
#endif
#if BQ_FORMAT_TOML
#include <bq/format/toml/detail/fields.hpp>
#endif
#if BQ_FORMAT_UBJSON
#include <bq/format/ubjson/detail/fields.hpp>
#endif
#if BQ_FORMAT_UE_INI
#include <bq/format/ue_ini/detail/fields.hpp>
#endif
#if BQ_FORMAT_XML
#include <bq/format/xml/detail/fields.hpp>
#endif
#if BQ_FORMAT_YAML
#include <bq/format/yaml/detail/fields.hpp>
#endif

#include <bq/codec/fieldset.hpp>
#include <bq/doc.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <type_traits>

namespace {

template <class Options>
constexpr bool has_field(std::string_view key) {
    constexpr auto table = field_table(bq::type_tag<Options>{});
    return table.contains(key);
}

template <class Options>
auto decode_options(bq::doc const& settings) {
    return bq::decode_fieldset<Options>(settings, field_table(bq::type_tag<Options>{}));
}

template <class Enum>
auto decode_enum(char const* text) {
    return bq::detail::decode<Enum>(bq::make_doc({{bq::self, text}}));
}

bool fails_with_invalid_text(auto const& result) {
    return !result.has_value() && result.error().reason == bq::conversion_reason::invalid_text;
}

template <class Options>
constexpr bool has_no_fields() {
    return std::is_same_v<decltype(field_table(bq::type_tag<Options>{})), bq::fieldset<>>;
}

template <class Options>
bool limits_decode(bq::doc const& settings, std::size_t depth, std::size_t entries) {
    auto const options = decode_options<Options>(settings);
    return options.has_value() && options->max_depth == depth && options->max_entries == entries;
}

template <class Options>
bool rejects_every_key() {
    auto const options = decode_options<Options>(bq::make_doc({{"indent", "2"}}));
    return !options.has_value() &&
           options.error().reason == bq::conversion_reason::invalid_structure &&
           decode_options<Options>(bq::doc()).has_value();
}

bq::doc const limit_settings = bq::make_doc({{"max_depth", "5"}, {"max_entries", "7"}});

} // namespace

BOOST_AUTO_TEST_SUITE(format_fields)

#if BQ_FORMAT_CSV
namespace csv = bq::format::csv;

static_assert(has_field<csv::read_options>("separator"));
static_assert(!has_field<csv::read_options>("max_depth"));

BOOST_AUTO_TEST_CASE(csv_read_fields_cover_every_member) {
    auto const options = decode_options<csv::read_options>(
        bq::make_doc({{"header", "false"}, {"separator", ";"}, {"max_entries", "7"}}));

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->header == false);
    BOOST_TEST(options->separator == ';');
    BOOST_TEST(options->max_entries == 7u);
}

BOOST_AUTO_TEST_CASE(csv_write_fields_cover_every_member) {
    auto const options = decode_options<csv::write_options>(bq::make_doc(
        {{"header", "false"}, {"separator", "\t"}, {"line_ending", "lf"}, {"quoting", "all"}}));

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->header == false);
    BOOST_TEST(options->separator == '\t');
    BOOST_TEST((options->line_ending == csv::line_ending::lf));
    BOOST_TEST((options->quoting == csv::quoting::all));
}

BOOST_AUTO_TEST_CASE(csv_enums_decode_every_enumerator_name) {
    BOOST_TEST((decode_enum<csv::line_ending>("crlf") == csv::line_ending::crlf));
    BOOST_TEST((decode_enum<csv::line_ending>("lf") == csv::line_ending::lf));
    BOOST_TEST((decode_enum<csv::quoting>("minimal") == csv::quoting::minimal));
    BOOST_TEST((decode_enum<csv::quoting>("all") == csv::quoting::all));
}

BOOST_AUTO_TEST_CASE(csv_enums_reject_other_text) {
    BOOST_TEST(fails_with_invalid_text(decode_enum<csv::line_ending>("LF")));
    BOOST_TEST(fails_with_invalid_text(decode_enum<csv::line_ending>("cr")));
    BOOST_TEST(fails_with_invalid_text(decode_enum<csv::line_ending>("")));
    BOOST_TEST(fails_with_invalid_text(decode_enum<csv::quoting>("all ")));
}
#endif

#if BQ_FORMAT_JSON
BOOST_AUTO_TEST_CASE(json_fields_cover_every_member) {
    namespace json = bq::format::json;
    BOOST_TEST(limits_decode<json::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<json::write_options>(bq::make_doc({{"indent", "4"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->indent == 4u);
}
#endif

#if BQ_FORMAT_YAML
BOOST_AUTO_TEST_CASE(yaml_fields_cover_every_member) {
    namespace yaml = bq::format::yaml;
    BOOST_TEST(limits_decode<yaml::read_options>(limit_settings, 5, 7));
    static_assert(has_no_fields<yaml::write_options>());
    BOOST_TEST(rejects_every_key<yaml::write_options>());
}
#endif

#if BQ_FORMAT_TOML
BOOST_AUTO_TEST_CASE(toml_fields_cover_every_member) {
    namespace toml = bq::format::toml;
    BOOST_TEST(limits_decode<toml::read_options>(limit_settings, 5, 7));
    static_assert(has_no_fields<toml::write_options>());
    BOOST_TEST(rejects_every_key<toml::write_options>());
}
#endif

#if BQ_FORMAT_UE_INI
BOOST_AUTO_TEST_CASE(ue_ini_fields_cover_every_member) {
    namespace ue_ini = bq::format::ue_ini;
    auto const read = decode_options<ue_ini::read_options>(bq::make_doc({{"max_entries", "7"}}));
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST(read->max_entries == 7u);
    BOOST_TEST(!has_field<ue_ini::read_options>("max_depth"));
    static_assert(has_no_fields<ue_ini::write_options>());
    BOOST_TEST(rejects_every_key<ue_ini::write_options>());
}
#endif

#if BQ_FORMAT_XML
namespace xml = bq::format::xml;

BOOST_AUTO_TEST_CASE(xml_read_fields_cover_every_member) {
    auto const options = decode_options<xml::read_options>(bq::make_doc(
        {{"max_depth", "5"}, {"max_entries", "7"}, {"whitespace", "drop"}, {"comments", "drop"}}));
    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->max_depth == 5u);
    BOOST_TEST(options->max_entries == 7u);
    BOOST_TEST((options->whitespace == xml::whitespace::drop));
    BOOST_TEST((options->comments == xml::comments::drop));
}

BOOST_AUTO_TEST_CASE(xml_write_fields_cover_every_member) {
    auto const options = decode_options<xml::write_options>(bq::make_doc({{"indent", "2"}}));
    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->indent == 2u);
}

BOOST_AUTO_TEST_CASE(xml_enums_decode_every_enumerator_name) {
    BOOST_TEST((decode_enum<xml::whitespace>("keep") == xml::whitespace::keep));
    BOOST_TEST((decode_enum<xml::whitespace>("drop") == xml::whitespace::drop));
    BOOST_TEST((decode_enum<xml::comments>("keep") == xml::comments::keep));
    BOOST_TEST((decode_enum<xml::comments>("drop") == xml::comments::drop));
}

BOOST_AUTO_TEST_CASE(xml_enums_reject_other_text) {
    BOOST_TEST(fails_with_invalid_text(decode_enum<xml::whitespace>("Keep")));
    BOOST_TEST(fails_with_invalid_text(decode_enum<xml::comments>("remove")));
}
#endif

#if BQ_FORMAT_CBOR
BOOST_AUTO_TEST_CASE(cbor_fields_cover_every_member) {
    namespace cbor = bq::format::cbor;
    BOOST_TEST(limits_decode<cbor::read_options>(limit_settings, 5, 7));
    static_assert(has_no_fields<cbor::write_options>());
    BOOST_TEST(rejects_every_key<cbor::write_options>());
}
#endif

#if BQ_FORMAT_MSGPACK
BOOST_AUTO_TEST_CASE(msgpack_fields_cover_every_member) {
    namespace msgpack = bq::format::msgpack;
    BOOST_TEST(limits_decode<msgpack::read_options>(limit_settings, 5, 7));
    static_assert(has_no_fields<msgpack::write_options>());
    BOOST_TEST(rejects_every_key<msgpack::write_options>());
}
#endif

#if BQ_FORMAT_BSON
BOOST_AUTO_TEST_CASE(bson_fields_cover_every_member) {
    namespace bson = bq::format::bson;
    BOOST_TEST(limits_decode<bson::read_options>(limit_settings, 5, 7));
    static_assert(has_no_fields<bson::write_options>());
    BOOST_TEST(rejects_every_key<bson::write_options>());
}
#endif

#if BQ_FORMAT_BQD
BOOST_AUTO_TEST_CASE(bqd_fields_cover_every_member) {
    namespace bqd = bq::format::bqd;
    BOOST_TEST(limits_decode<bqd::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<bqd::write_options>(
        bq::make_doc({{"max_alignment", "8"}, {"max_run", "0"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->max_alignment == 8u);
    BOOST_TEST(write->max_run == 0u);
}
#endif

#if BQ_FORMAT_UBJSON
namespace ubjson = bq::format::ubjson;

BOOST_AUTO_TEST_CASE(ubjson_fields_cover_every_member) {
    BOOST_TEST(limits_decode<ubjson::read_options>(limit_settings, 5, 7));
    auto const write =
        decode_options<ubjson::write_options>(bq::make_doc({{"optimization", "none"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST((write->optimization == ubjson::optimization::none));
}

BOOST_AUTO_TEST_CASE(ubjson_enum_decodes_every_enumerator_name) {
    BOOST_TEST((decode_enum<ubjson::optimization>("count") == ubjson::optimization::count));
    BOOST_TEST((decode_enum<ubjson::optimization>("none") == ubjson::optimization::none));
    BOOST_TEST(fails_with_invalid_text(decode_enum<ubjson::optimization>("size")));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
