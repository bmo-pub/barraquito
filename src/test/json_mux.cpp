#include <bq/format.hpp>
#include <bq/format/json/error.hpp>

#include <boost/test/unit_test.hpp>

#include <expected>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace mux = bq::format::mux;

using namespace std::string_view_literals;

mux::base const& json = bq::format::json::mux_base();

std::expected<std::string, mux::error>
write_text(bq::doc const& tree, mux::profile_base const& profile, bq::doc const& settings = {}) {
    std::stringbuf buffer;
    mux::text_sink sink(buffer);
    if (auto written = json.write({tree, profile, settings}, sink); !written) {
        return std::unexpected(written.error());
    }
    return buffer.str();
}

std::expected<bq::doc, mux::error> read_text(std::string_view text,
                                             mux::profile_base const& profile) {
    bq::doc root;
    bq::doc const settings;
    if (auto read = json.read({text, profile, settings, root}); !read) {
        return std::unexpected(read.error());
    }
    return root;
}

} // namespace

BOOST_AUTO_TEST_SUITE(json_mux)

BOOST_AUTO_TEST_CASE(the_json_base_is_one_object_with_the_json_names) {
    std::vector<std::string_view> profiles;
    for (auto const* profile : json.profiles()) {
        profiles.push_back(profile->name());
    }

    BOOST_TEST((&bq::format::json::mux_base() == &json));
    BOOST_TEST(json.name() == "json"sv);
    BOOST_TEST(
        (std::vector(json.extensions().begin(), json.extensions().end()) == std::vector{"json"sv}));
    BOOST_TEST((profiles == std::vector{"native"sv, "interop"sv}));
    BOOST_TEST((json.kind() == mux::data_kind::text));
}

BOOST_AUTO_TEST_CASE(a_document_round_trips_through_the_json_base_with_each_profile) {
    auto const tree = bq::make_doc({{"name", "bq"}, {"list", {{"", "1"}, {"", "2"}}}});
    for (auto const* profile : json.profiles()) {
        auto const text = write_text(tree, *profile);
        BOOST_TEST_REQUIRE(text.has_value(), profile->name());
        auto const read = read_text(*text, *profile);
        BOOST_TEST_REQUIRE(read.has_value(), profile->name());
        BOOST_TEST((*read == tree), profile->name());
    }
}

BOOST_AUTO_TEST_CASE(the_json_base_writes_with_its_settings) {
    auto const text = write_text(bq::make_doc({{"a", "1"}}), *json.profiles()[0],
                                 bq::make_doc({{"indent", "2"}}));

    BOOST_TEST_REQUIRE(text.has_value());
    BOOST_TEST(*text == "{\n  \"a\": \"1\"\n}");
}

BOOST_AUTO_TEST_CASE(a_json_read_error_keeps_its_line_and_column) {
    auto const read = read_text("{\n  \"a\": ]", *json.profiles()[0]);

    BOOST_TEST_REQUIRE(!read.has_value());
    BOOST_TEST((read.error().code == bq::format::json::read_errc::syntax));
    BOOST_TEST(read.error().offset == 9u);
    BOOST_TEST(read.error().line == 2u);
    BOOST_TEST(read.error().column == 8u);
    BOOST_TEST((read.error().format == &json));
}

BOOST_AUTO_TEST_CASE(a_json_write_error_keeps_its_tree) {
    auto const tree = bq::make_doc({{"a", {{bq::self, "x"}, {"$bq:t", "num"}}}});
    auto const& interop = *json.profiles()[1];

    auto const text = write_text(tree, interop);

    BOOST_TEST_REQUIRE(!text.has_value());
    BOOST_TEST((text.error().code == bq::format::json::write_errc::invalid_value));
    BOOST_TEST(text.error().tree == &tree.children().begin()->second);
    BOOST_TEST((text.error().profile == &interop));
}

BOOST_AUTO_TEST_CASE(the_json_base_checks_its_settings) {
    BOOST_TEST(
        json.check_settings(bq::make_doc({{"indent", "2"}, {"max_depth", "8"}})).has_value());
    auto const unknown = json.check_settings(bq::make_doc({{"separator", ","}}));
    BOOST_TEST_REQUIRE(!unknown.has_value());
    BOOST_TEST((unknown.error().code == mux::errc::unknown_setting));
}

BOOST_AUTO_TEST_SUITE_END()
