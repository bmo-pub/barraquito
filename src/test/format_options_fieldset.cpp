#if BQ_FORMAT_BQD
#include <bq/format/bqd/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_BSON
#include <bq/format/bson/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_CSV
#include <bq/format/csv/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_TOML
#include <bq/format/toml/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_UBJSON
#include <bq/format/ubjson/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_UE_INI
#include <bq/format/ue_ini/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_XML
#include <bq/format/xml/detail/options_fieldset.hpp>
#endif
#if BQ_FORMAT_YAML
#include <bq/format/yaml/detail/options_fieldset.hpp>
#endif

#include <bq/codec/fieldset.hpp>
#include <bq/doc.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/line_ending.hpp>

#include <boost/test/unit_test.hpp>

#include <string_view>
#include <type_traits>

namespace {

template <class Options>
constexpr bool has_field(std::string_view key) {
    constexpr auto table = fieldset_of(bq::type_tag<Options>{});
    return table.contains(key);
}

template <class Options>
auto decode_options(bq::doc const& settings) {
    return bq::decode_fieldset<Options>(settings, fieldset_of(bq::type_tag<Options>{}));
}

template <class Enum>
auto decode_enum(char const* text) {
    return bq::detail::decode<Enum>(bq::make_doc({{bq::self, text}}));
}

bool fails_with_invalid_text(auto const& result) {
    return !result.has_value() && result.error().reason == bq::conversion_reason::invalid_text;
}

template <class Options>
bool limits_decode(bq::doc const& settings, std::size_t depth, std::size_t entries) {
    auto const options = decode_options<Options>(settings);
    return options.has_value() && options->max_depth == depth && options->max_entries == entries;
}

bq::doc const limit_settings = bq::make_doc({{"max_depth", "5"}, {"max_entries", "7"}});

} // namespace

BOOST_AUTO_TEST_SUITE(format_options_fieldset)

BOOST_AUTO_TEST_CASE(the_shared_line_ending_decodes_lf_and_crlf) {
    using bq::format::line_ending;
    BOOST_TEST((decode_enum<line_ending>("lf") == line_ending::lf));
    BOOST_TEST((decode_enum<line_ending>("crlf") == line_ending::crlf));
    BOOST_TEST(fails_with_invalid_text(decode_enum<line_ending>("CRLF")));
    BOOST_TEST(fails_with_invalid_text(decode_enum<line_ending>("cr")));
}

#if BQ_FORMAT_CSV
namespace csv = bq::format::csv;

static_assert(std::is_same_v<csv::line_ending, bq::format::line_ending>);
static_assert(csv::write_options{}.line_ending == csv::line_ending::crlf);

static_assert(has_field<csv::read_options>("separator"));
static_assert(has_field<csv::read_options>("quote"));
static_assert(has_field<csv::write_options>("quote"));
static_assert(has_field<csv::write_options>("bom"));
static_assert(csv::read_options{}.quote == '"');
static_assert(csv::write_options{}.quote == '"');
static_assert(!csv::write_options{}.bom);
static_assert(!has_field<csv::read_options>("max_depth"));

BOOST_AUTO_TEST_CASE(csv_read_fieldset_covers_every_member) {
    auto const options = decode_options<csv::read_options>(bq::make_doc(
        {{"header", "false"}, {"separator", ";"}, {"quote", "'"}, {"max_entries", "7"}}));

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->header == false);
    BOOST_TEST(options->separator == ';');
    BOOST_TEST(options->quote == '\'');
    BOOST_TEST(options->max_entries == 7u);
}

BOOST_AUTO_TEST_CASE(csv_write_fieldset_covers_every_member) {
    auto const options = decode_options<csv::write_options>(bq::make_doc({{"header", "false"},
                                                                          {"separator", "\t"},
                                                                          {"quote", "'"},
                                                                          {"line_ending", "lf"},
                                                                          {"quoting", "all"},
                                                                          {"bom", "true"}}));

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->header == false);
    BOOST_TEST(options->separator == '\t');
    BOOST_TEST((options->line_ending == csv::line_ending::lf));
    BOOST_TEST((options->quoting == csv::quoting::all));
    BOOST_TEST(options->quote == '\'');
    BOOST_TEST(options->bom == true);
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
BOOST_AUTO_TEST_CASE(json_fieldset_covers_every_member) {
    namespace json = bq::format::json;
    BOOST_TEST(limits_decode<json::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<json::write_options>(bq::make_doc({{"indent", "4"},
                                                                         {"text_limit", "9"},
                                                                         {"ascii", "true"},
                                                                         {"final_newline", "true"},
                                                                         {"line_ending", "crlf"},
                                                                         {"flow_width", "11"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->indent == 4u);
    BOOST_TEST(write->flow_width == 11u);
    BOOST_TEST(write->text_limit == 9u);
    BOOST_TEST(write->ascii);
    BOOST_TEST(write->final_newline);
    BOOST_TEST((write->line_ending == bq::format::line_ending::crlf));
}

BOOST_AUTO_TEST_CASE(json_write_options_default_to_the_documented_values) {
    bq::format::json::write_options const options;
    BOOST_TEST(options.indent == 0u);
    BOOST_TEST(options.text_limit == 16384u);
    BOOST_TEST(!options.ascii);
    BOOST_TEST(!options.final_newline);
    BOOST_TEST((options.line_ending == bq::format::line_ending::lf));
    BOOST_TEST(options.flow_width == 0u);
}
#endif

#if BQ_FORMAT_YAML
BOOST_AUTO_TEST_CASE(yaml_fieldset_covers_every_member) {
    namespace yaml = bq::format::yaml;
    BOOST_TEST(limits_decode<yaml::read_options>(limit_settings, 5, 7));
    auto const read = decode_options<yaml::read_options>(bq::make_doc({{"dereference", "true"}}));
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST(read->dereference);

    auto const write =
        decode_options<yaml::write_options>(bq::make_doc({{"indent", "4"},
                                                          {"indentless_sequences", "true"},
                                                          {"line_width", "0"},
                                                          {"max_plain_size", "7"},
                                                          {"base64_line_width", "8"},
                                                          {"text_limit", "9"},
                                                          {"plain_yaml11_words", "true"},
                                                          {"ascii", "true"},
                                                          {"line_ending", "crlf"},
                                                          {"flow_width", "11"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->indent == 4u);
    BOOST_TEST(write->flow_width == 11u);
    BOOST_TEST(write->indentless_sequences);
    BOOST_TEST(write->line_width == 0u);
    BOOST_TEST(write->max_plain_size == 7u);
    BOOST_TEST(write->base64_line_width == 8u);
    BOOST_TEST(write->text_limit == 9u);
    BOOST_TEST(write->plain_yaml11_words);
    BOOST_TEST(write->ascii);
    BOOST_TEST((write->line_ending == bq::format::line_ending::crlf));
}

BOOST_AUTO_TEST_CASE(yaml_write_defaults_are_the_fixed_layout) {
    constexpr bq::format::yaml::write_options options;
    static_assert(options.indent == 2 && !options.indentless_sequences);
    static_assert(options.line_width == 120 && options.max_plain_size == 128);
    static_assert(options.base64_line_width == 76 && options.text_limit == 16384);
    static_assert(!options.plain_yaml11_words && !options.ascii);
    static_assert(options.line_ending == bq::format::line_ending::lf && options.flow_width == 0);
    static_assert(!bq::format::yaml::read_options{}.dereference);
}
#endif

#if BQ_FORMAT_TOML
BOOST_AUTO_TEST_CASE(toml_fieldset_covers_every_member) {
    namespace toml = bq::format::toml;
    BOOST_TEST(limits_decode<toml::read_options>(limit_settings, 5, 7));
    auto const write =
        decode_options<toml::write_options>(bq::make_doc({{"line_width", "0"},
                                                          {"base64_line_width", "8"},
                                                          {"text_limit", "9"},
                                                          {"indent", "4"},
                                                          {"multiline_arrays", "true"},
                                                          {"literal_strings", "true"},
                                                          {"dotted_tables", "true"},
                                                          {"ascii", "true"},
                                                          {"compact", "true"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->line_width == 0u);
    BOOST_TEST(write->base64_line_width == 8u);
    BOOST_TEST(write->text_limit == 9u);
    BOOST_TEST(write->indent == 4u);
    BOOST_TEST(write->multiline_arrays);
    BOOST_TEST(write->literal_strings);
    BOOST_TEST(write->dotted_tables);
    BOOST_TEST(write->ascii);
    BOOST_TEST(write->compact);
}

BOOST_AUTO_TEST_CASE(toml_write_defaults_are_the_fixed_layout) {
    constexpr bq::format::toml::write_options options;
    static_assert(options.line_width == 120 && options.base64_line_width == 76);
    static_assert(options.text_limit == 16384 && options.indent == 2);
    static_assert(!options.multiline_arrays && !options.literal_strings);
    static_assert(!options.dotted_tables && !options.ascii && !options.compact);
}
#endif

#if BQ_FORMAT_UE_INI
BOOST_AUTO_TEST_CASE(ue_ini_fieldset_covers_every_member) {
    namespace ue_ini = bq::format::ue_ini;
    auto const read = decode_options<ue_ini::read_options>(bq::make_doc({{"max_entries", "7"}}));
    BOOST_TEST_REQUIRE(read.has_value());
    BOOST_TEST(read->max_entries == 7u);
    BOOST_TEST(!has_field<ue_ini::read_options>("max_depth"));
    auto const write =
        decode_options<ue_ini::write_options>(bq::make_doc({{"line_ending", "crlf"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST((write->line_ending == bq::format::line_ending::crlf));
    BOOST_TEST(!decode_options<ue_ini::write_options>(bq::make_doc({{"line_ending", "cr"}})));
}

BOOST_AUTO_TEST_CASE(ue_ini_write_options_default_to_lf) {
    BOOST_TEST((bq::format::ue_ini::write_options{}.line_ending == bq::format::line_ending::lf));
}
#endif

#if BQ_FORMAT_XML
namespace xml = bq::format::xml;

BOOST_AUTO_TEST_CASE(xml_read_fieldset_covers_every_member) {
    auto const options = decode_options<xml::read_options>(bq::make_doc(
        {{"max_depth", "5"}, {"max_entries", "7"}, {"whitespace", "drop"}, {"comments", "drop"}}));
    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->max_depth == 5u);
    BOOST_TEST(options->max_entries == 7u);
    BOOST_TEST((options->whitespace == xml::whitespace::drop));
    BOOST_TEST((options->comments == xml::comments::drop));
}

BOOST_AUTO_TEST_CASE(xml_write_fieldset_covers_every_member) {
    auto const options =
        decode_options<xml::write_options>(bq::make_doc({{"indent", "2"},
                                                         {"text_limit", "9"},
                                                         {"base64_line_width", "8"},
                                                         {"declaration", "true"},
                                                         {"ascii", "true"},
                                                         {"line_ending", "crlf"},
                                                         {"final_newline", "true"}}));
    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->indent == 2u);
    BOOST_TEST(options->text_limit == 9u);
    BOOST_TEST(options->base64_line_width == 8u);
    BOOST_TEST(options->declaration);
    BOOST_TEST(options->ascii);
    BOOST_TEST((options->line_ending == bq::format::line_ending::crlf));
    BOOST_TEST(options->final_newline);
}

BOOST_AUTO_TEST_CASE(xml_write_defaults_are_the_fixed_layout) {
    xml::write_options const options;
    BOOST_TEST(options.indent == 0u);
    BOOST_TEST(options.text_limit == 16384u);
    BOOST_TEST(options.base64_line_width == 76u);
    BOOST_TEST(!options.declaration);
    BOOST_TEST(!options.ascii);
    BOOST_TEST((options.line_ending == bq::format::line_ending::lf));
    BOOST_TEST(!options.final_newline);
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
BOOST_AUTO_TEST_CASE(cbor_fieldset_covers_every_member) {
    namespace cbor = bq::format::cbor;
    BOOST_TEST(limits_decode<cbor::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<cbor::write_options>(bq::make_doc({{"text_limit", "9"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->text_limit == 9u);
    static_assert(cbor::write_options{}.text_limit == 4096);
}
#endif

#if BQ_FORMAT_MSGPACK
BOOST_AUTO_TEST_CASE(msgpack_fieldset_covers_every_member) {
    namespace msgpack = bq::format::msgpack;
    BOOST_TEST(limits_decode<msgpack::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<msgpack::write_options>(bq::make_doc({{"text_limit", "9"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->text_limit == 9u);
    static_assert(msgpack::write_options{}.text_limit == 4096);
}
#endif

#if BQ_FORMAT_BSON
BOOST_AUTO_TEST_CASE(bson_fieldset_covers_every_member) {
    namespace bson = bq::format::bson;
    BOOST_TEST(limits_decode<bson::read_options>(limit_settings, 5, 7));
    auto const write = decode_options<bson::write_options>(bq::make_doc({{"text_limit", "9"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST(write->text_limit == 9u);
    static_assert(bson::write_options{}.text_limit == 4096);
}
#endif

#if BQ_FORMAT_BQD
BOOST_AUTO_TEST_CASE(bqd_fieldset_covers_every_member) {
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

BOOST_AUTO_TEST_CASE(ubjson_fieldset_covers_every_member) {
    BOOST_TEST(limits_decode<ubjson::read_options>(limit_settings, 5, 7));
    auto const write =
        decode_options<ubjson::write_options>(
        bq::make_doc({{"optimization", "none"}, {"text_limit", "9"}}));
    BOOST_TEST_REQUIRE(write.has_value());
    BOOST_TEST((write->optimization == ubjson::optimization::none));
    BOOST_TEST(write->text_limit == 9u);
    static_assert(ubjson::write_options{}.text_limit == 4096);
}

BOOST_AUTO_TEST_CASE(ubjson_enum_decodes_every_enumerator_name) {
    BOOST_TEST((decode_enum<ubjson::optimization>("count") == ubjson::optimization::count));
    BOOST_TEST((decode_enum<ubjson::optimization>("none") == ubjson::optimization::none));
    BOOST_TEST(fails_with_invalid_text(decode_enum<ubjson::optimization>("size")));
}
#endif

BOOST_AUTO_TEST_SUITE_END()
