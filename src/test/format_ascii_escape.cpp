#include <bq/format/detail/ascii_escape.hpp>

#include <boost/test/unit_test.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace {

using bq::format::detail::ascii_escape;
using bq::format::detail::ascii_escape_syntax;

std::string escaped_text(std::string_view text, ascii_escape_syntax syntax) {
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        auto const escape = ascii_escape(text, at, syntax);
        BOOST_REQUIRE(escape.text_size() != 0);
        out += escape.written().empty() ? text.substr(at, escape.text_size()) : escape.written();
        at += escape.text_size();
    }
    return out;
}

constexpr auto u_and_long_u = ascii_escape_syntax::u_and_long_u;
constexpr auto utf16_u = ascii_escape_syntax::utf16_u;
constexpr auto xml_hex_reference = ascii_escape_syntax::xml_hex_reference;

} // namespace

BOOST_AUTO_TEST_SUITE(format_ascii_escape)

BOOST_AUTO_TEST_CASE(ascii_bytes_are_not_escaped) {
    for (auto const syntax : {u_and_long_u, utf16_u, xml_hex_reference}) {
        for (std::string_view const text : {"a", "\x7F", "\n", "~"}) {
            auto const escape = ascii_escape(text, 0, syntax);
            BOOST_TEST(escape.text_size() == 1u);
            BOOST_TEST(escape.written().empty());
        }
        BOOST_TEST(escaped_text("plain text", syntax) == "plain text");
    }
}

BOOST_AUTO_TEST_CASE(a_two_byte_sequence_is_one_bmp_escape) {
    BOOST_TEST(ascii_escape("\xC3\xA9", 0, u_and_long_u).text_size() == 2u);
    BOOST_TEST(escaped_text("caf\xC3\xA9", u_and_long_u) == "caf\\u00E9");
    BOOST_TEST(escaped_text("caf\xC3\xA9", utf16_u) == "caf\\u00e9");
    BOOST_TEST(escaped_text("caf\xC3\xA9", xml_hex_reference) == "caf&#x00E9;");
    BOOST_TEST(escaped_text("\xC2\x80", u_and_long_u) == "\\u0080");
}

BOOST_AUTO_TEST_CASE(a_three_byte_sequence_is_one_bmp_escape) {
    BOOST_TEST(ascii_escape("\xE2\x82\xAC", 0, utf16_u).text_size() == 3u);
    BOOST_TEST(escaped_text("\xE2\x82\xAC", u_and_long_u) == "\\u20AC");
    BOOST_TEST(escaped_text("\xE2\x82\xAC", utf16_u) == "\\u20ac");
    BOOST_TEST(escaped_text("\xE2\x82\xAC", xml_hex_reference) == "&#x20AC;");
}

BOOST_AUTO_TEST_CASE(the_last_bmp_code_point_keeps_four_digits) {
    BOOST_TEST(escaped_text("\xEF\xBF\xBF", u_and_long_u) == "\\uFFFF");
    BOOST_TEST(escaped_text("\xEF\xBF\xBF", utf16_u) == "\\uffff");
    BOOST_TEST(escaped_text("\xEF\xBF\xBF", xml_hex_reference) == "&#xFFFF;");
}

BOOST_AUTO_TEST_CASE(the_first_code_point_above_the_bmp_uses_the_long_form) {
    BOOST_TEST(escaped_text("\xF0\x90\x80\x80", u_and_long_u) == "\\U00010000");
    BOOST_TEST(escaped_text("\xF0\x90\x80\x80", utf16_u) == "\\ud800\\udc00");
    BOOST_TEST(escaped_text("\xF0\x90\x80\x80", xml_hex_reference) == "&#x10000;");
}

BOOST_AUTO_TEST_CASE(a_four_byte_sequence_is_one_escape) {
    BOOST_TEST(ascii_escape("\xF0\x9F\x98\x80", 0, u_and_long_u).text_size() == 4u);
    BOOST_TEST(escaped_text("a\xF0\x9F\x98\x80z", u_and_long_u) == "a\\U0001F600z");
    BOOST_TEST(escaped_text("a\xF0\x9F\x98\x80z", utf16_u) == "a\\ud83d\\ude00z");
    BOOST_TEST(escaped_text("a\xF0\x9F\x98\x80z", xml_hex_reference) == "a&#x1F600;z");
}

BOOST_AUTO_TEST_CASE(the_last_code_point_is_the_longest_escape) {
    BOOST_TEST(escaped_text("\xF4\x8F\xBF\xBF", u_and_long_u) == "\\U0010FFFF");
    BOOST_TEST(escaped_text("\xF4\x8F\xBF\xBF", utf16_u) == "\\udbff\\udfff");
    BOOST_TEST(escaped_text("\xF4\x8F\xBF\xBF", xml_hex_reference) == "&#x10FFFF;");
}

BOOST_AUTO_TEST_CASE(an_ill_formed_sequence_has_no_size) {
    for (std::string_view const text :
         {"\x80", "\xC3", "\xC0\x80", "\xED\xA0\x80", "\xF5\x80\x80\x80"}) {
        auto const escape = ascii_escape(text, 0, u_and_long_u);
        BOOST_TEST(escape.text_size() == 0u);
        BOOST_TEST(escape.written().empty());
    }
}

BOOST_AUTO_TEST_SUITE_END()
