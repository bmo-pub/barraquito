#include <bq/detail/parse_number.hpp>
#include <bq/format/detail/binary/number.hpp>

#include "support.hpp"

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace {

namespace binary = bq::format::detail::binary;

std::string_view integer_text(bool negative, std::uint64_t magnitude) {
    static binary::integer_text_buffer buffer;
    return binary::integer_text({negative, magnitude}, buffer);
}

std::string_view float_text(std::uint64_t bits, std::uint8_t width) {
    static binary::float_text_buffer buffer;
    return binary::float_text(bits, width, buffer);
}

template <class T>
std::errc parse_error(std::string_view text) {
    T value{};
    return bq::detail::parse_number(text, value);
}

template <class T>
std::optional<T> parsed(std::string_view text) {
    T value{};
    if (bq::detail::parse_number(text, value) != std::errc{}) {
        return std::nullopt;
    }
    return value;
}

std::string big_text(bool negative, std::string_view magnitude) {
    std::string out;
    binary::big_integer_text(negative, magnitude, out);
    return out;
}

struct parsed_big_integer {
    bool valid;
    bool negative;
    std::string magnitude;
};

parsed_big_integer big_bytes(std::string_view text) {
    parsed_big_integer result{false, false, {}};
    result.valid = binary::parse_big_integer(text, result.negative, result.magnitude);
    return result;
}

std::optional<binary::signed_integer> integer(std::string_view text) {
    return binary::parse_integer(text);
}

} // namespace

BOOST_AUTO_TEST_SUITE(binary_helpers)

BOOST_AUTO_TEST_CASE(integer_text_covers_both_ends_of_the_range) {
    BOOST_TEST(integer_text(false, 0) == "0");
    BOOST_TEST(integer_text(false, 18446744073709551615u) == "18446744073709551615");
    BOOST_TEST(integer_text(true, 0) == "-1");
    BOOST_TEST(integer_text(true, 499) == "-500");
    BOOST_TEST(integer_text(true, 18446744073709551614u) == "-18446744073709551615");
    BOOST_TEST(integer_text(true, 18446744073709551615u) == "-18446744073709551616");
}

// Values from RFC 8949 Appendix A.
BOOST_AUTO_TEST_CASE(half_floats_decode_as_rfc_8949_appendix_d) {
    BOOST_TEST(binary::half_to_float(0x0000) == 0.0f);
    BOOST_TEST(std::signbit(binary::half_to_float(0x8000)));
    BOOST_TEST(binary::half_to_float(0x3C00) == 1.0f);
    BOOST_TEST(binary::half_to_float(0x3E00) == 1.5f);
    BOOST_TEST(binary::half_to_float(0x7BFF) == 65504.0f);
    BOOST_TEST(binary::half_to_float(0x0001) == 5.960464477539063e-8f);
    BOOST_TEST(binary::half_to_float(0x0400) == 0.00006103515625f);
    BOOST_TEST(binary::half_to_float(0xC400) == -4.0f);
    BOOST_TEST(binary::half_to_float(0x7C00) == INFINITY);
    BOOST_TEST(binary::half_to_float(0xFC00) == -INFINITY);
    BOOST_TEST(std::isnan(binary::half_to_float(0x7E00)));
}

BOOST_AUTO_TEST_CASE(float_text_is_the_shortest_text_of_the_source_width) {
    BOOST_TEST(float_text(0x3E00, 2) == "1.5");
    BOOST_TEST(float_text(0x7BFF, 2) == "65504");
    BOOST_TEST(float_text(0x0001, 2) == "5.9604645e-08");
    BOOST_TEST(float_text(0x3DCCCCCD, 4) == "0.1");
    BOOST_TEST(float_text(0x47C35000, 4) == "1e+05");
    BOOST_TEST(float_text(0x3FB999999999999A, 8) == "0.1");
    BOOST_TEST(float_text(0x3FF0000000000000, 8) == "1");
    BOOST_TEST(float_text(0xC010666666666666, 8) == "-4.1");
    BOOST_TEST(float_text(0x7E37E43C8800759C, 8) == "1e+300");
    BOOST_TEST(float_text(0x8000000000000000, 8) == "-0");
}

BOOST_AUTO_TEST_CASE(infinities_and_nans_have_one_spelling_at_every_width) {
    BOOST_TEST(float_text(0x7C00, 2) == "inf");
    BOOST_TEST(float_text(0xFC00, 2) == "-inf");
    BOOST_TEST(float_text(0x7F800000, 4) == "inf");
    BOOST_TEST(float_text(0xFF800000, 4) == "-inf");
    BOOST_TEST(float_text(0x7FF0000000000000, 8) == "inf");
    BOOST_TEST(float_text(0x7E00, 2) == "nan");
    BOOST_TEST(float_text(0xFE01, 2) == "nan");
    BOOST_TEST(float_text(0x7FC00000, 4) == "nan");
    BOOST_TEST(float_text(0xFFF8000000000001, 8) == "nan");
}

BOOST_AUTO_TEST_CASE(big_integer_magnitude_bytes_are_decimal_text) {
    using namespace std::string_view_literals;
    BOOST_TEST(big_text(false, "") == "0");
    BOOST_TEST(big_text(true, "") == "-1");
    BOOST_TEST(big_text(false, "\x00\x00\x01\x00"sv) == "256");
    BOOST_TEST(big_text(false, "\x01\x00\x00\x00\x00\x00\x00\x00\x00"sv) == "18446744073709551616");
    BOOST_TEST(big_text(true, "\x01\x00\x00\x00\x00\x00\x00\x00\x00"sv) == "-18446744073709551617");
    BOOST_TEST(big_text(true, "\xFF\xFF"sv) == "-65536");
    BOOST_TEST(big_text(false, "\x0D\xE0\xB6\xB3\xA7\x64\x00\x00"sv) == "1000000000000000000");
    BOOST_TEST(big_text(false, std::string(64, '\xFF')) ==
               "134078079299425970995740249982058461274793658205923933777235614437217640300735469"
               "76801874298166903427690031858186486050853753882811946569946433649006084095");
}

BOOST_AUTO_TEST_CASE(decimal_text_is_shortest_big_integer_magnitude_bytes) {
    using namespace std::string_view_literals;
    auto const check = [](std::string_view text, bool negative, std::string_view magnitude) {
        auto const result = big_bytes(text);
        return result.valid && result.negative == negative && result.magnitude == magnitude;
    };
    BOOST_TEST(check("0", false, ""));
    BOOST_TEST(check("-1", true, ""));
    BOOST_TEST(check("256", false, "\x01\x00"sv));
    BOOST_TEST(check("18446744073709551616", false, "\x01\x00\x00\x00\x00\x00\x00\x00\x00"sv));
    BOOST_TEST(check("-18446744073709551617", true, "\x01\x00\x00\x00\x00\x00\x00\x00\x00"sv));
    BOOST_TEST(check("-65536", true, "\xFF\xFF"));
    BOOST_TEST(check("1000000000000000000", false, "\x0D\xE0\xB6\xB3\xA7\x64\x00\x00"sv));
    BOOST_TEST(
        check("13407807929942597099574024998205846127479365820592393377723561443721764030073546976"
              "801874298166903427690031858186486050853753882811946569946433649006084095",
              false, std::string(64, '\xFF')));
    BOOST_TEST(!big_bytes("").valid);
    BOOST_TEST(!big_bytes("-").valid);
    BOOST_TEST(!big_bytes("+1").valid);
    BOOST_TEST(!big_bytes("1.0").valid);
    BOOST_TEST(!big_bytes("-0").valid);
    BOOST_TEST(!big_bytes("01").valid);
}

BOOST_AUTO_TEST_CASE(decimal_text_is_a_sign_and_a_64_bit_magnitude) {
    auto const check = [](std::string_view text, bool negative, std::uint64_t magnitude) {
        return integer(text) == binary::signed_integer{negative, magnitude};
    };
    BOOST_TEST(check("0", false, 0));
    BOOST_TEST(check("18446744073709551615", false, 18446744073709551615u));
    BOOST_TEST(check("-1", true, 0));
    BOOST_TEST(check("-500", true, 499));
    BOOST_TEST(check("-18446744073709551616", true, 18446744073709551615u));
    BOOST_TEST(!integer("18446744073709551616"));
    BOOST_TEST(!integer("-18446744073709551617"));
    BOOST_TEST(!integer("1.0"));
    BOOST_TEST(!integer(""));
    BOOST_TEST(!integer("-0"));
    BOOST_TEST(!integer("007"));
}

BOOST_AUTO_TEST_CASE(half_floats_encode_with_round_to_nearest_even) {
    BOOST_TEST((binary::float_to_half(0.0f) == std::optional<std::uint16_t>(0x0000)));
    BOOST_TEST((binary::float_to_half(-0.0f) == std::optional<std::uint16_t>(0x8000)));
    BOOST_TEST((binary::float_to_half(1.5f) == std::optional<std::uint16_t>(0x3E00)));
    BOOST_TEST((binary::float_to_half(65504.0f) == std::optional<std::uint16_t>(0x7BFF)));
    BOOST_TEST(
        (binary::float_to_half(5.960464477539063e-8f) == std::optional<std::uint16_t>(0x0001)));
    BOOST_TEST((binary::float_to_half(0.00006103515625f) == std::optional<std::uint16_t>(0x0400)));
    BOOST_TEST((binary::float_to_half(-4.0f) == std::optional<std::uint16_t>(0xC400)));
    BOOST_TEST((binary::float_to_half(INFINITY) == std::optional<std::uint16_t>(0x7C00)));
    BOOST_TEST((binary::float_to_half(-INFINITY) == std::optional<std::uint16_t>(0xFC00)));
    BOOST_TEST((binary::float_to_half(NAN) == std::optional<std::uint16_t>(0x7E00)));
    // 1 + 2^-11 is halfway between 1 and 1 + 2^-10: the even one wins.
    BOOST_TEST((binary::float_to_half(1.00048828125f) == std::optional<std::uint16_t>(0x3C00)));
    BOOST_TEST((binary::float_to_half(1.00146484375f) == std::optional<std::uint16_t>(0x3C02)));
    BOOST_TEST((binary::float_to_half(1.0005f) == std::optional<std::uint16_t>(0x3C01)));
    // 2^-25 is half the smallest subnormal and rounds to even (zero); a bit more rounds up.
    BOOST_TEST((binary::float_to_half(2.98023223876953125e-8f) == std::optional<std::uint16_t>(0)));
    BOOST_TEST((binary::float_to_half(3.0e-8f) == std::optional<std::uint16_t>(0x0001)));
    BOOST_TEST((binary::float_to_half(1.0e-10f) == std::optional<std::uint16_t>(0)));
    // 65520 rounds up to 2^16, which is out of range.
    BOOST_TEST((binary::float_to_half(65519.0f) == std::optional<std::uint16_t>(0x7BFF)));
    BOOST_TEST(!binary::float_to_half(65520.0f).has_value());
    BOOST_TEST(!binary::float_to_half(1.0e10f).has_value());
}

BOOST_AUTO_TEST_CASE(float_text_reads_at_a_named_width) {
    using bits = std::optional<std::uint64_t>;
    BOOST_TEST((binary::float_bits("1.5", 2) == bits(0x3E00)));
    BOOST_TEST((binary::float_bits("65504", 2) == bits(0x7BFF)));
    BOOST_TEST((binary::float_bits("5.9604645e-08", 2) == bits(0x0001)));
    BOOST_TEST((binary::float_bits("0.1", 4) == bits(0x3DCCCCCD)));
    BOOST_TEST((binary::float_bits("1e+05", 4) == bits(0x47C35000)));
    BOOST_TEST((binary::float_bits("0.1", 8) == bits(0x3FB999999999999A)));
    BOOST_TEST((binary::float_bits("-0", 8) == bits(0x8000000000000000)));
    BOOST_TEST((binary::float_bits("1e+300", 8) == bits(0x7E37E43C8800759C)));
    BOOST_TEST((binary::float_bits("inf", 2) == bits(0x7C00)));
    BOOST_TEST((binary::float_bits("-inf", 4) == bits(0xFF800000)));
    BOOST_TEST((binary::float_bits("nan", 2) == bits(0x7E00)));
    BOOST_TEST((binary::float_bits("nan", 4) == bits(0x7FC00000)));
    BOOST_TEST((binary::float_bits("nan", 8) == bits(0x7FF8000000000000)));
    BOOST_TEST(!binary::float_bits("65520", 2).has_value());
    BOOST_TEST(!binary::float_bits("1e39", 4).has_value());
    BOOST_TEST(!binary::float_bits("1e309", 8).has_value());
    BOOST_TEST(!binary::float_bits("", 8).has_value());
    BOOST_TEST(!binary::float_bits("1.0x", 8).has_value());
    BOOST_TEST(!binary::float_bits("+1", 8).has_value());
    BOOST_TEST(!binary::float_bits("infinity", 8).has_value());
    BOOST_TEST(!binary::float_bits("NaN", 8).has_value());
}

using binary_float_types = boost::mpl::list<float, double>;

BOOST_AUTO_TEST_CASE_TEMPLATE(float_parse_reports_out_of_range_like_from_chars, T,
                              binary_float_types) {
    for (std::string_view const text : {"1e400", "-1e400", "1e-400"}) {
        BOOST_TEST((parse_error<T>(text) == std::errc::result_out_of_range), text);
    }
}

BOOST_AUTO_TEST_CASE(float_parse_reports_float_range_errors) {
    BOOST_TEST((parse_error<float>("1e39") == std::errc::result_out_of_range));
    BOOST_TEST((parse_error<float>("1e-50") == std::errc::result_out_of_range));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(float_parse_rejects_text_that_is_not_strict_decimal, T,
                              binary_float_types) {
    for (std::string_view const text : bq::test::non_decimal_number_texts) {
        BOOST_TEST((parse_error<T>(text) == std::errc::invalid_argument), text);
    }
    for (std::string_view const text : {"1.5e3x", ""}) {
        BOOST_TEST((parse_error<T>(text) == std::errc::invalid_argument), text);
    }
}

BOOST_AUTO_TEST_CASE_TEMPLATE(float_parse_accepts_partial_mantissas_and_negative_zero, T,
                              binary_float_types) {
    BOOST_TEST((parsed<T>(".5") == std::optional<T>(T(0.5))));
    BOOST_TEST((parsed<T>("5.") == std::optional<T>(T(5))));
    auto const zero = parsed<T>("-0");
    BOOST_TEST_REQUIRE(zero.has_value());
    BOOST_TEST(*zero == T(0));
    BOOST_TEST(std::signbit(*zero));
}

BOOST_AUTO_TEST_CASE(float_parse_accepts_subnormals) {
    BOOST_TEST((parsed<double>("4.9e-324") ==
                std::optional<double>(std::numeric_limits<double>::denorm_min())));
    BOOST_TEST(
        (parsed<float>("1e-45") == std::optional<float>(std::numeric_limits<float>::denorm_min())));
}

BOOST_AUTO_TEST_SUITE_END()
