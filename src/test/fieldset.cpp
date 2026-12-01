#include <bq/codec/fieldset.hpp>
#include <bq/doc.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <utility>

namespace {

struct sample_options {
    std::size_t max_depth = 64;
    int offset = -1;
    unsigned short port = 80;
    bool header = true;
    char separator = ',';
};

inline constexpr auto sample_fields = bq::fieldset{
    std::pair{"max_depth", &sample_options::max_depth},
    std::pair{"offset", &sample_options::offset}, std::pair{"port", &sample_options::port},
    std::pair{"header", &sample_options::header},
    std::pair{"separator", &sample_options::separator}};

static_assert(sample_fields.contains("max_depth"));
static_assert(!sample_fields.contains("indent"));
static_assert(!bq::fieldset{}.contains(""));

} // namespace

BOOST_AUTO_TEST_SUITE(fieldset)

BOOST_AUTO_TEST_CASE(decode_fieldset_decodes_numbers_from_text) {
    auto const settings = bq::make_doc({{"max_depth", "256"}, {"offset", "-7"}, {"port", "8080"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->max_depth == 256u);
    BOOST_TEST(options->offset == -7);
    BOOST_TEST(options->port == 8080);
}

BOOST_AUTO_TEST_CASE(decode_fieldset_decodes_bool_and_char_from_text) {
    auto const settings = bq::make_doc({{"header", "false"}, {"separator", ";"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->header == false);
    BOOST_TEST(options->separator == ';');
}

BOOST_AUTO_TEST_CASE(decode_fieldset_starts_from_the_defaults) {
    auto const settings = bq::make_doc({{"offset", "3"}});

    auto const options = bq::decode_fieldset<sample_options>(
        settings, sample_fields, sample_options{.max_depth = 9, .port = 443});

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->max_depth == 9u);
    BOOST_TEST(options->offset == 3);
    BOOST_TEST(options->port == 443);
    BOOST_TEST(options->separator == ',');
}

BOOST_AUTO_TEST_CASE(decode_fieldset_of_an_empty_document_gives_the_defaults) {
    auto const options = bq::decode_fieldset<sample_options>(bq::doc(), sample_fields);

    BOOST_TEST_REQUIRE(options.has_value());
    BOOST_TEST(options->max_depth == 64u);
    BOOST_TEST(options->header == true);
}

BOOST_AUTO_TEST_CASE(decode_fieldset_fails_on_an_unknown_key) {
    auto const settings = bq::make_doc({{"max_depth", "8"}, {"indent", "2"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(!options.has_value());
    BOOST_TEST((options.error().reason == bq::conversion_reason::invalid_structure));
}

BOOST_AUTO_TEST_CASE(decode_fieldset_fails_on_a_bad_value) {
    auto const settings = bq::make_doc({{"max_depth", "deep"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(!options.has_value());
    BOOST_TEST((options.error().reason == bq::conversion_reason::invalid_text));
}

BOOST_AUTO_TEST_CASE(decode_fieldset_fails_on_a_bool_that_is_not_true_or_false) {
    auto const settings = bq::make_doc({{"header", "yes"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(!options.has_value());
    BOOST_TEST((options.error().reason == bq::conversion_reason::invalid_text));
}

BOOST_AUTO_TEST_CASE(decode_fieldset_fails_on_a_char_of_more_than_one_byte) {
    auto const settings = bq::make_doc({{"separator", ";;"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(!options.has_value());
    BOOST_TEST((options.error().reason == bq::conversion_reason::incompatible_size));
}

BOOST_AUTO_TEST_CASE(decode_fieldset_fails_on_a_number_out_of_range) {
    auto const settings = bq::make_doc({{"offset", "99999999999999999999"}});

    auto const options = bq::decode_fieldset<sample_options>(settings, sample_fields);

    BOOST_TEST_REQUIRE(!options.has_value());
    BOOST_TEST((options.error().reason == bq::conversion_reason::out_of_range));
}

BOOST_AUTO_TEST_CASE(fieldset_decode_sets_the_member_named_by_the_key) {
    sample_options options;

    auto const decoded = sample_fields.decode("offset", bq::make_doc({{bq::self, "12"}}), options);

    BOOST_TEST_REQUIRE(decoded.has_value());
    BOOST_TEST(*decoded == true);
    BOOST_TEST(options.offset == 12);
    BOOST_TEST(options.max_depth == 64u);
}

BOOST_AUTO_TEST_CASE(fieldset_decode_of_an_unknown_key_is_false_and_changes_nothing) {
    sample_options options;

    auto const decoded = sample_fields.decode("indent", bq::make_doc({{bq::self, "2"}}), options);

    BOOST_TEST_REQUIRE(decoded.has_value());
    BOOST_TEST(*decoded == false);
    BOOST_TEST(options.offset == -1);
}

BOOST_AUTO_TEST_CASE(fieldset_decode_of_a_bad_value_fails_and_keeps_the_member) {
    sample_options options;

    auto const decoded = sample_fields.decode("port", bq::make_doc({{bq::self, "x"}}), options);

    BOOST_TEST_REQUIRE(!decoded.has_value());
    BOOST_TEST((decoded.error().reason == bq::conversion_reason::invalid_text));
    BOOST_TEST(options.port == 80);
}

BOOST_AUTO_TEST_SUITE_END()
