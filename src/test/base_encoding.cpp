#include <bq/base_encoding.hpp>
#include <bq/flexarray.hpp>

#include "support.hpp"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <list>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace {

template <bq::base_alphabet A, class R>
constexpr std::string encoded(R&& bytes, bq::base_encode_options options = {}) {
    return std::forward<R>(bytes) | bq::views::base_encode<A>(options) |
           std::ranges::to<std::string>();
}

template <bq::base_alphabet A, class R>
std::string eagerly_encoded(R&& bytes, bq::base_encode_options options = {}) {
    std::string text;
    auto const result = bq::base_encode<A>(
        std::forward<R>(bytes),
        std::ranges::subrange(std::back_inserter(text), std::unreachable_sentinel), options);
    BOOST_TEST(result.has_value());
    return text;
}

template <bq::base_alphabet A, std::size_t N>
constexpr auto eagerly_encoded_array(std::string_view bytes, bq::base_encode_options options = {}) {
    std::array<char, N> text{};
    auto const result = bq::base_encode<A>(bytes, text, options);
    return std::pair{text, result.has_value() ? result.value() - text.begin() : -1};
}

std::string_view errc_name(bq::base_decode_errc errc) {
    switch (errc) {
    case bq::base_decode_errc::invalid_character:
        return "invalid_character";
    case bq::base_decode_errc::incomplete_group:
        return "incomplete_group";
    case bq::base_decode_errc::nonzero_pad_bits:
        return "nonzero_pad_bits";
    case bq::base_decode_errc::invalid_padding:
        return "invalid_padding";
    case bq::base_decode_errc::data_after_padding:
        return "data_after_padding";
    case bq::base_decode_errc::sink_full:
        return "sink_full";
    }
    return "unknown";
}

std::string described(bq::base_decode_error error) {
    return std::string(errc_name(error.errc)) + " at " + std::to_string(error.offset);
}

std::string as_text(std::span<std::byte const> bytes) {
    std::string text;
    for (auto byte : bytes) {
        text.push_back(static_cast<char>(byte));
    }
    return text;
}

template <bq::base_alphabet A>
std::string decoded(std::string_view text) {
    std::vector<std::byte> bytes;
    auto const result = bq::base_decode<A>(
        text, std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
    auto const size = bq::base_decoded_size<A>(text);
    if (!result) {
        BOOST_TEST((!size && size.error() == result.error()));
        return described(result.error());
    }
    BOOST_TEST((size && *size == bytes.size()));
    return as_text(bytes);
}

template <bq::base_alphabet A, std::size_t N>
constexpr auto decoded_array(std::string_view text) {
    std::array<std::byte, N> bytes{};
    auto const result = bq::base_decode<A>(text, bytes);
    return std::pair{bytes, result.has_value() ? result.value() - bytes.begin() : -1};
}

template <bq::base_alphabet A, class R>
std::string lazily_decoded(R&& text) {
    std::string bytes;
    try {
        for (auto byte : std::forward<R>(text) | bq::views::base_decode<A>) {
            bytes.push_back(static_cast<char>(byte));
        }
    } catch (bq::base_decode_exception const& exception) {
        return described(exception.error());
    }
    return bytes;
}

using base64_text = decltype(std::string_view() | bq::views::base_encode<bq::base64>);
using base64_istream =
    decltype(std::declval<std::ranges::istream_view<char>&>() | bq::views::base_encode<bq::base64>);
using base64_owned = decltype(std::vector<std::byte>() | bq::views::base_encode<bq::base64>);

static_assert(std::ranges::forward_range<base64_text>);
static_assert(!std::ranges::bidirectional_range<base64_text>);
static_assert(std::ranges::sized_range<base64_text>);
static_assert(std::ranges::borrowed_range<base64_text>);
static_assert(std::same_as<std::ranges::range_value_t<base64_text>, char>);
static_assert(std::ranges::input_range<base64_istream>);
static_assert(!std::ranges::forward_range<base64_istream>);
static_assert(!std::ranges::sized_range<base64_istream>);
static_assert(!std::ranges::borrowed_range<base64_owned>);
static_assert(std::ranges::sized_range<base64_owned>);
static_assert(
    std::ranges::sized_range<decltype(std::declval<std::vector<std::byte>&>() |
                                      std::views::drop_while([](std::byte) { return false; }) |
                                      bq::views::base_encode<bq::base64>)>);
static_assert(std::same_as<base64_text, bq::base_encode_view<std::string_view, bq::base64>>);

using namespace std::string_view_literals;
static_assert(std::ranges::equal("foobar"sv | bq::views::base_encode<bq::base64>, "Zm9vYmFy"sv));
static_assert(std::ranges::equal(bq::views::base_encode<bq::base64>("fooba"sv), "Zm9vYmE"sv));
static_assert(std::ranges::empty(""sv | bq::views::base_encode<bq::base64>));
static_assert(bq::base_encoded_size<bq::base64>(0) == 0);
static_assert(bq::base_encoded_size<bq::base64>(4) == 6);
static_assert(std::ranges::equal("fooba"sv | bq::views::base_encode<bq::base64>({.pad = true,
                                                                                 .line_length = 2}),
                                 "Zm\n9v\nYm\nE="sv));
static_assert(bq::base_encoded_size<bq::base64>(5, {.pad = true, .line_length = 2}) == 11);
static_assert(bq::base_encoded_size<bq::base64>(
                  5, {.pad = true, .line_length = 2, .line_break = bq::base_line_break::crlf}) ==
              14);
static_assert(std::ranges::size("foob"sv | bq::views::base_encode<bq::base64>) == 6);

static_assert(bq::base_decoded_size<bq::base64>("Zm9vYmE="sv) == 5);
static_assert(bq::base_decoded_size<bq::base64>("Zm9v YmE"sv) == 5);
static_assert(bq::base_decoded_size<bq::base64>("Zm-v"sv).error() ==
              bq::base_decode_error{bq::base_decode_errc::invalid_character, 2});
static_assert(decoded_array<bq::base64, 4>("Zm9vYg=="sv) ==
              std::pair{std::array{std::byte{'f'}, std::byte{'o'}, std::byte{'o'}, std::byte{'b'}},
                        std::ptrdiff_t{4}});

using base64_bytes = decltype(std::string_view() | bq::views::base_decode<bq::base64>);
using base64_istream_bytes =
    decltype(std::declval<std::ranges::istream_view<char>&>() | bq::views::base_decode<bq::base64>);
static_assert(std::same_as<base64_bytes, bq::base_decode_view<std::string_view, bq::base64>>);
static_assert(std::ranges::forward_range<base64_bytes>);
static_assert(!std::ranges::bidirectional_range<base64_bytes>);
static_assert(!std::ranges::sized_range<base64_bytes>);
static_assert(std::ranges::borrowed_range<base64_bytes>);
static_assert(std::same_as<std::ranges::range_value_t<base64_bytes>, std::byte>);
static_assert(std::ranges::input_range<base64_istream_bytes>);
static_assert(!std::ranges::forward_range<base64_istream_bytes>);
static_assert(
    !std::ranges::borrowed_range<decltype(std::string() | bq::views::base_decode<bq::base64>)>);
static_assert(std::ranges::equal("Zm9v YmE="sv | bq::views::base_decode<bq::base64>,
                                 std::array{std::byte{'f'}, std::byte{'o'}, std::byte{'o'},
                                            std::byte{'b'}, std::byte{'a'}}));
static_assert(std::ranges::empty(" "sv | bq::views::base_decode<bq::base64>));

constexpr bq::base_alphabet base64url{
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_", '='};
constexpr bq::base_alphabet base32{"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567", '='};
constexpr bq::base_alphabet base2{"01"};

template <bq::base_alphabet A>
struct alphabet_constant {};

template <std::size_t N>
struct fixed_text {
    char text[N];

    constexpr fixed_text(char const (&literal)[N]) { std::ranges::copy(literal, text); }

    constexpr std::string_view view() const { return {text, N - 1}; }
};

template <fixed_text Characters, char Pad = '\0', fixed_text Aliases = "">
concept accepted_alphabet = requires {
    typename alphabet_constant<bq::base_alphabet(
        Characters.view(), Pad == '\0' ? std::nullopt : std::optional<char>(Pad), Aliases.view())>;
};

static_assert(accepted_alphabet<"01">);
static_assert(accepted_alphabet<"0123456789ABCDEF", '\0', "aAbBcCdDeEfF">);
static_assert(
    accepted_alphabet<"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/", '='>);
static_assert(!accepted_alphabet<"">);
static_assert(!accepted_alphabet<"0">);
static_assert(!accepted_alphabet<"012">);
static_assert(!accepted_alphabet<"012345">);
static_assert(
    !accepted_alphabet<"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/!">);
static_assert(!accepted_alphabet<"0120">);
static_assert(!accepted_alphabet<"01", '1'>);
static_assert(accepted_alphabet<"01", '='>);
static_assert(!accepted_alphabet<"01", '=', "=1">);
static_assert(!accepted_alphabet<"01", '\0', "1x">);
static_assert(!accepted_alphabet<"01", '\0', "a2">);
static_assert(!accepted_alphabet<"01", '\0', "a0b">);
static_assert(!accepted_alphabet<"01", '\0', "a0a1">);
static_assert(!accepted_alphabet<"0 ">);
static_assert(!accepted_alphabet<"0\t">);
static_assert(!accepted_alphabet<"0\r">);
static_assert(!accepted_alphabet<"0\n">);
static_assert(!accepted_alphabet<"01", ' '>);
static_assert(!accepted_alphabet<"01", '\0', "\n0">);

static_assert(std::ranges::equal("foobar"sv | bq::views::base_encode<bq::base16>,
                                 "666F6F626172"sv));
static_assert(bq::base_encoded_size<bq::base16>(3, {.pad = true, .line_length = 4}) == 7);
static_assert(bq::base_decoded_size<bq::base16>("666f6F"sv) == 3);
static_assert(eagerly_encoded_array<bq::base64, 8>("foobar"sv) ==
              std::pair{std::array{'Z', 'm', '9', 'v', 'Y', 'm', 'F', 'y'}, std::ptrdiff_t{8}});
static_assert(eagerly_encoded_array<bq::base64, 9>("f"sv, {.pad = true, .line_length = 3}) ==
              std::pair{std::array{'Z', 'g', '=', '\n', '=', '\0', '\0', '\0', '\0'},
                        std::ptrdiff_t{5}});
static_assert(eagerly_encoded_array<bq::base16, 4>("foo"sv).second == -1);
static_assert(bq::base_decoded_size<base32>("MZXW6YQ="sv) == 4);
static_assert(std::ranges::equal("-_8"sv | bq::views::base_decode<base64url>,
                                 std::array{std::byte{0xFB}, std::byte{0xFF}}));

template <bq::base_alphabet A>
std::string reference_encoded(std::string_view bytes, bq::base_encode_options options) {
    std::string characters;
    std::uint32_t pending = 0;
    int pending_bits = 0;
    for (unsigned char byte : bytes) {
        pending = (pending << 8) | byte;
        pending_bits += 8;
        while (pending_bits >= A.bits) {
            pending_bits -= A.bits;
            characters.push_back(A.characters[(pending >> pending_bits) & ((1u << A.bits) - 1)]);
        }
    }
    if (pending_bits > 0) {
        characters.push_back(
            A.characters[(pending << (A.bits - pending_bits)) & ((1u << A.bits) - 1)]);
    }
    if (options.pad && A.has_pad) {
        while (characters.size() % static_cast<std::size_t>(A.group_characters()) != 0) {
            characters.push_back(A.pad);
        }
    }
    if (options.line_length == 0) {
        return characters;
    }
    std::string lines;
    for (std::size_t i = 0; i < characters.size(); ++i) {
        if (i != 0 && i % options.line_length == 0) {
            lines += options.line_break == bq::base_line_break::crlf ? "\r\n" : "\n";
        }
        lines.push_back(characters[i]);
    }
    return lines;
}

template <bq::base_alphabet A>
void check_encoding_matches_reference() {
    std::string text(40, '\0');
    for (std::size_t i = 0; i < text.size(); ++i) {
        text[i] = static_cast<char>(i * 151 + 7);
    }
    for (bool pad : {false, true}) {
        for (std::size_t line_length : {0, 1, 2, 3, 4, 5, 7, 8, 76}) {
            for (auto line_break : {bq::base_line_break::lf, bq::base_line_break::crlf}) {
                bq::base_encode_options const options{pad, line_length, line_break};
                for (std::size_t length = 0; length <= text.size(); ++length) {
                    auto const input = std::string_view(text).substr(0, length);
                    auto const expected = reference_encoded<A>(input, options);
                    BOOST_TEST(encoded<A>(input, options) == expected);
                    BOOST_TEST(eagerly_encoded<A>(input, options) == expected);
                    std::string exact(expected.size(), '\0');
                    auto const end = bq::base_encode<A>(input, std::span(exact), options);
                    BOOST_TEST((end && *end == std::span(exact).end()));
                    BOOST_TEST(exact == expected);
                    for (bool lazily : {true, false}) {
                        std::istringstream stream{std::string(input)};
                        stream >> std::noskipws;
                        auto chars = std::views::istream<char>(stream);
                        BOOST_TEST((lazily ? encoded<A>(chars, options)
                                           : eagerly_encoded<A>(chars, options)) == expected);
                    }
                }
            }
        }
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(base_encoding)

BOOST_AUTO_TEST_CASE(base64_encodes_rfc_4648_vectors_without_padding) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<bq::base64>(""sv) == "");
    BOOST_TEST(encoded<bq::base64>("f"sv) == "Zg");
    BOOST_TEST(encoded<bq::base64>("fo"sv) == "Zm8");
    BOOST_TEST(encoded<bq::base64>("foo"sv) == "Zm9v");
    BOOST_TEST(encoded<bq::base64>("foob"sv) == "Zm9vYg");
    BOOST_TEST(encoded<bq::base64>("fooba"sv) == "Zm9vYmE");
    BOOST_TEST(encoded<bq::base64>("foobar"sv) == "Zm9vYmFy");
}

BOOST_AUTO_TEST_CASE(base64_encodes_every_byte_element_type) {
    std::array const bytes{std::byte{0xFB}, std::byte{0xFF}, std::byte{0x00}};
    std::array const unsigned_chars{static_cast<unsigned char>(0xFB),
                                    static_cast<unsigned char>(0xFF),
                                    static_cast<unsigned char>(0)};
    std::array const signed_chars{static_cast<signed char>(-5), static_cast<signed char>(-1),
                                  static_cast<signed char>(0)};
    std::array const chars{static_cast<char>(0xFB), static_cast<char>(0xFF), '\0'};
    BOOST_TEST(encoded<bq::base64>(bytes) == "+/8A");
    BOOST_TEST(encoded<bq::base64>(unsigned_chars) == "+/8A");
    BOOST_TEST(encoded<bq::base64>(signed_chars) == "+/8A");
    BOOST_TEST(encoded<bq::base64>(chars) == "+/8A");
}

BOOST_AUTO_TEST_CASE(base64_encodes_an_input_only_range) {
    std::istringstream stream("foobar");
    BOOST_TEST(encoded<bq::base64>(std::views::istream<char>(stream)) == "Zm9vYmFy");
}

BOOST_AUTO_TEST_CASE(base64_encoded_size_is_the_view_size) {
    std::string const text = "foobar and some more text";
    for (std::size_t length = 0; length <= text.size(); ++length) {
        auto const view =
            std::string_view(text).substr(0, length) | bq::views::base_encode<bq::base64>;
        BOOST_TEST(view.size() == bq::base_encoded_size<bq::base64>(length));
        BOOST_TEST(view.size() ==
                   encoded<bq::base64>(std::string_view(text).substr(0, length)).size());
    }
}

BOOST_AUTO_TEST_CASE(base64_encodes_rfc_4648_vectors_with_padding) {
    using namespace std::string_view_literals;
    bq::base_encode_options const padded{.pad = true};
    BOOST_TEST(encoded<bq::base64>(""sv, padded) == "");
    BOOST_TEST(encoded<bq::base64>("f"sv, padded) == "Zg==");
    BOOST_TEST(encoded<bq::base64>("fo"sv, padded) == "Zm8=");
    BOOST_TEST(encoded<bq::base64>("foo"sv, padded) == "Zm9v");
    BOOST_TEST(encoded<bq::base64>("foob"sv, padded) == "Zm9vYg==");
    BOOST_TEST(encoded<bq::base64>("fooba"sv, padded) == "Zm9vYmE=");
    BOOST_TEST(encoded<bq::base64>("foobar"sv, padded) == "Zm9vYmFy");
}

BOOST_AUTO_TEST_CASE(default_options_give_unpadded_single_line_output) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<bq::base64>("fooba"sv, {}) == "Zm9vYmE");
}

BOOST_AUTO_TEST_CASE(base64_wraps_lines_between_lines_only) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<bq::base64>("foobar"sv, {.line_length = 4}) == "Zm9v\nYmFy");
    BOOST_TEST(encoded<bq::base64>("foobar"sv, {.line_length = 3}) == "Zm9\nvYm\nFy");
    BOOST_TEST(encoded<bq::base64>("fooba"sv, {.pad = true, .line_length = 4}) == "Zm9v\nYmE=");
    BOOST_TEST(encoded<bq::base64>("f"sv, {.pad = true, .line_length = 3}) == "Zg=\n=");
    BOOST_TEST(encoded<bq::base64>("foobar"sv, {.line_length = 8}) == "Zm9vYmFy");
    BOOST_TEST(encoded<bq::base64>("foobar"sv, {.line_length = 100}) == "Zm9vYmFy");
    BOOST_TEST(encoded<bq::base64>(""sv, {.pad = true, .line_length = 4}) == "");
}

BOOST_AUTO_TEST_CASE(base64_wraps_lines_with_crlf) {
    using namespace std::string_view_literals;
    bq::base_encode_options const mime{
        .pad = true, .line_length = 4, .line_break = bq::base_line_break::crlf};
    BOOST_TEST(encoded<bq::base64>("foobar"sv, mime) == "Zm9v\r\nYmFy");
    BOOST_TEST(encoded<bq::base64>("foob"sv, mime) == "Zm9v\r\nYg==");
    BOOST_TEST(encoded<bq::base64>("foob"sv,
                                   {.line_length = 1, .line_break = bq::base_line_break::crlf}) ==
               "Z\r\nm\r\n9\r\nv\r\nY\r\ng");
}

BOOST_AUTO_TEST_CASE(base64_encoded_size_is_the_view_size_for_every_option) {
    std::string const text = "foobar and some more text";
    for (bool pad : {false, true}) {
        for (std::size_t line_length : {0, 1, 3, 4, 5, 76}) {
            for (auto line_break : {bq::base_line_break::lf, bq::base_line_break::crlf}) {
                bq::base_encode_options const options{pad, line_length, line_break};
                for (std::size_t length = 0; length <= text.size(); ++length) {
                    auto const input = std::string_view(text).substr(0, length);
                    auto const view = input | bq::views::base_encode<bq::base64>(options);
                    BOOST_TEST(view.size() == bq::base_encoded_size<bq::base64>(length, options));
                    BOOST_TEST(view.size() == encoded<bq::base64>(input, options).size());
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(base64_decodes_rfc_4648_vectors) {
    BOOST_TEST(decoded<bq::base64>("") == "");
    BOOST_TEST(decoded<bq::base64>("Zg") == "f");
    BOOST_TEST(decoded<bq::base64>("Zg==") == "f");
    BOOST_TEST(decoded<bq::base64>("Zm8") == "fo");
    BOOST_TEST(decoded<bq::base64>("Zm8=") == "fo");
    BOOST_TEST(decoded<bq::base64>("Zm9v") == "foo");
    BOOST_TEST(decoded<bq::base64>("Zm9vYg") == "foob");
    BOOST_TEST(decoded<bq::base64>("Zm9vYg==") == "foob");
    BOOST_TEST(decoded<bq::base64>("Zm9vYmE") == "fooba");
    BOOST_TEST(decoded<bq::base64>("Zm9vYmE=") == "fooba");
    BOOST_TEST(decoded<bq::base64>("Zm9vYmFy") == "foobar");
}

BOOST_AUTO_TEST_CASE(base64_decode_ignores_whitespace_in_every_position) {
    std::string const text = "Zm9vYg==";
    for (char space : {' ', '\t', '\r', '\n'}) {
        for (std::size_t position = 0; position <= text.size(); ++position) {
            auto spaced = text;
            spaced.insert(position, 2, space);
            BOOST_TEST(decoded<bq::base64>(spaced) == "foob", "space at " << position);
        }
    }
    BOOST_TEST(decoded<bq::base64>(" \t\r\n") == "");
    BOOST_TEST(decoded<bq::base64>("Zm9v\r\nYmFy\r\n") == "foobar");
}

BOOST_AUTO_TEST_CASE(base64_decode_rejects_invalid_characters) {
    BOOST_TEST(decoded<bq::base64>("Zm-v") == "invalid_character at 2");
    BOOST_TEST(decoded<bq::base64>("Zm_v") == "invalid_character at 2");
    BOOST_TEST(decoded<bq::base64>("Zm9v.") == "invalid_character at 4");
    BOOST_TEST(decoded<bq::base64>(std::string_view("Zm\0v", 4)) == "invalid_character at 2");
    BOOST_TEST(decoded<bq::base64>("Zm\xC3\xA9") == "invalid_character at 2");
}

BOOST_AUTO_TEST_CASE(base64_decode_rejects_bad_final_groups) {
    BOOST_TEST(decoded<bq::base64>("Q") == "incomplete_group at 0");
    BOOST_TEST(decoded<bq::base64>("Zm9vY ") == "incomplete_group at 4");
    BOOST_TEST(decoded<bq::base64>("Q===") == "incomplete_group at 0");
    BOOST_TEST(decoded<bq::base64>("QR") == "nonzero_pad_bits at 1");
    BOOST_TEST(decoded<bq::base64>("QR==") == "nonzero_pad_bits at 1");
    BOOST_TEST(decoded<bq::base64>("QUJ") == "nonzero_pad_bits at 2");
    BOOST_TEST(decoded<bq::base64>("QR==x") == "nonzero_pad_bits at 1");
}

BOOST_AUTO_TEST_CASE(base64_decode_rejects_invalid_padding) {
    BOOST_TEST(decoded<bq::base64>("=") == "invalid_padding at 0");
    BOOST_TEST(decoded<bq::base64>("Q=") == "invalid_padding at 2");
    BOOST_TEST(decoded<bq::base64>("QQ=") == "invalid_padding at 3");
    BOOST_TEST(decoded<bq::base64>("QQ= ") == "invalid_padding at 4");
    BOOST_TEST(decoded<bq::base64>("QQ=x") == "invalid_padding at 3");
    BOOST_TEST(decoded<bq::base64>("QQQ==") == "invalid_padding at 4");
    BOOST_TEST(decoded<bq::base64>("QQQQ=") == "invalid_padding at 4");
}

BOOST_AUTO_TEST_CASE(base64_decode_rejects_data_after_padding) {
    BOOST_TEST(decoded<bq::base64>("QQ==") == "A");
    BOOST_TEST(decoded<bq::base64>("Q Q = = \n") == "A");
    BOOST_TEST(decoded<bq::base64>("QQ==x") == "data_after_padding at 4");
    BOOST_TEST(decoded<bq::base64>("QQ==QQ==") == "data_after_padding at 4");
    BOOST_TEST(decoded<bq::base64>("QQ== -") == "data_after_padding at 5");
}

BOOST_AUTO_TEST_CASE(base64_decode_reports_a_full_bounded_sink) {
    std::array<std::byte, 4> bytes{};
    auto const result = bq::base_decode<bq::base64>(std::string_view("Zm9vYmFy"), bytes);
    BOOST_TEST(!result.has_value());
    BOOST_TEST(described(result.error()) == "sink_full at 6");
    BOOST_TEST(as_text(bytes) == "foob");
}

BOOST_AUTO_TEST_CASE(base64_decode_fills_an_exact_bounded_sink) {
    std::array<std::byte, 6> bytes{};
    auto const result = bq::base_decode<bq::base64>(std::string_view("Zm9vYmFy"), std::span(bytes));
    BOOST_TEST(result.has_value());
    BOOST_TEST((result.value() == std::span(bytes).end()));
    BOOST_TEST(as_text(bytes) == "foobar");
}

BOOST_AUTO_TEST_CASE(base64_decodes_into_a_presized_flexarray) {
    std::string_view const text = "Zm9vYmE=";
    bq::flexarray<std::byte> bytes(bq::base_decoded_size<bq::base64>(text).value());
    auto const result = bq::base_decode<bq::base64>(text, bytes);
    BOOST_TEST((result.has_value() && result.value() == bytes.end()));
    BOOST_TEST(as_text(bytes) == "fooba");

    bq::flexarray<std::byte> short_bytes(4);
    auto const full = bq::base_decode<bq::base64>(text, short_bytes);
    BOOST_TEST(described(full.error()) == "sink_full at 6");
    BOOST_TEST(as_text(short_bytes) == "foob");
}

BOOST_AUTO_TEST_CASE(base64_round_trips_every_byte_value) {
    std::vector<unsigned char> bytes(256);
    std::iota(bytes.begin(), bytes.end(), static_cast<unsigned char>(0));
    for (bool pad : {false, true}) {
        auto const text = encoded<bq::base64>(bytes, {.pad = pad, .line_length = 76});
        BOOST_TEST(decoded<bq::base64>(text) ==
                   std::string(reinterpret_cast<char const*>(bytes.data()), bytes.size()));
    }
}

BOOST_AUTO_TEST_CASE(base64_decodes_an_input_only_range) {
    std::istringstream stream("Zm9vYmE=");
    std::vector<std::byte> bytes;
    auto const result = bq::base_decode<bq::base64>(
        std::views::istream<char>(stream),
        std::ranges::subrange(std::back_inserter(bytes), std::unreachable_sentinel));
    BOOST_TEST(result.has_value());
    BOOST_TEST(as_text(bytes) == "fooba");
}

BOOST_AUTO_TEST_CASE(group_decoding_matches_character_decoding) {
    std::string const plain = "Zm9vYmFyYmF6cXV4Zm9vYmFyYmF6cXV4";
    std::vector<std::string> texts{plain + "==", plain.substr(0, 30) + "==",
                                   plain.substr(0, 31) + "=", plain.substr(0, 31) + "Q"};
    for (std::size_t size = 0; size <= plain.size(); ++size) {
        texts.push_back(plain.substr(0, size));
    }
    for (std::size_t position = 0; position <= plain.size(); ++position) {
        for (char inserted : {' ', '\n', '=', '-', 'Q', '\0'}) {
            auto text = plain;
            text.insert(position, 1, inserted);
            texts.push_back(text);
        }
    }
    auto const outcome = [](auto const& result, std::span<std::byte> sink) {
        auto const written =
            result ? std::to_string(result.value() - sink.begin()) : described(result.error());
        return written + " " + as_text(sink);
    };
    for (auto const& text : texts) {
        auto const grouped_size = bq::base_decoded_size<bq::base64>(text);
        auto const character_size = bq::base_decoded_size<bq::base64>(bq::test::input_only(text));
        BOOST_TEST((grouped_size == character_size), "size of \"" << text << "\"");
        for (std::size_t capacity = 0; capacity <= 26; ++capacity) {
            std::vector<std::byte> grouped(capacity);
            std::vector<std::byte> by_character(capacity);
            auto const grouped_result = bq::base_decode<bq::base64>(text, std::span(grouped));
            auto const character_result =
                bq::base_decode<bq::base64>(bq::test::input_only(text), std::span(by_character));
            BOOST_TEST(outcome(grouped_result, grouped) == outcome(character_result, by_character),
                       "input \"" << text << "\", capacity " << capacity);
        }
    }
}

BOOST_AUTO_TEST_CASE(lazy_decode_matches_eager_decode) {
    for (std::string_view text :
         {"",         " ",     "Zg",    "Zg==",  "Zm8=",     "Zm9v",   "Zm9vYmE", "Zm9v\r\nYmFy",
          "Q = = = ", "Zm-v",  "Zm_v",  "Zm9v.", "Q",        "Zm9vY ", "Q===",    "QR",
          "QR==",     "QUJ",   "QR==x", "=",     "Q=",       "QQ=",    "QQ= ",    "QQ=x",
          "QQQ==",    "QQQQ=", "QQ==",  "QQ==x", "QQ==QQ==", "QQ== -"}) {
        BOOST_TEST(lazily_decoded<bq::base64>(text) == decoded<bq::base64>(text),
                   "input \"" << text << "\"");
    }
}

BOOST_AUTO_TEST_CASE(lazy_decode_throws_from_begin_and_increment) {
    BOOST_CHECK_THROW(std::ignore =
                          (std::string_view("Z-") | bq::views::base_decode<bq::base64>).begin(),
                      bq::base_decode_exception);
    auto view = std::string_view("Zm9vQ") | bq::views::base_decode<bq::base64>;
    auto it = view.begin();
    BOOST_TEST((*it == std::byte{'f'}));
    BOOST_TEST((*++it == std::byte{'o'}));
    BOOST_TEST((*++it == std::byte{'o'}));
    BOOST_CHECK_THROW(++it, bq::base_decode_exception);
}

BOOST_AUTO_TEST_CASE(lazy_decode_exception_names_the_error) {
    try {
        std::ignore =
            std::ranges::distance(std::string_view("QQ==x") | bq::views::base_decode<bq::base64>);
        BOOST_FAIL("no exception");
    } catch (std::runtime_error const& exception) {
        std::string const what = exception.what();
        BOOST_TEST(what.find("data_after_padding") != std::string::npos);
        BOOST_TEST(what.find('4') != std::string::npos);
    }
}

BOOST_AUTO_TEST_CASE(lazy_decode_reads_an_input_only_range) {
    std::istringstream stream("Zm9vYmE=");
    BOOST_TEST(lazily_decoded<bq::base64>(std::views::istream<char>(stream)) == "fooba");
}

BOOST_AUTO_TEST_CASE(base16_encodes_rfc_4648_vectors_in_uppercase) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<bq::base16>(""sv) == "");
    BOOST_TEST(encoded<bq::base16>("f"sv) == "66");
    BOOST_TEST(encoded<bq::base16>("fo"sv) == "666F");
    BOOST_TEST(encoded<bq::base16>("foo"sv) == "666F6F");
    BOOST_TEST(encoded<bq::base16>("foob"sv) == "666F6F62");
    BOOST_TEST(encoded<bq::base16>("fooba"sv) == "666F6F6261");
    BOOST_TEST(encoded<bq::base16>("foobar"sv) == "666F6F626172");
}

BOOST_AUTO_TEST_CASE(base16_ignores_the_pad_option) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<bq::base16>("foo"sv, {.pad = true}) == "666F6F");
    BOOST_TEST(encoded<bq::base16>("foo"sv, {.pad = true, .line_length = 4}) == "666F\n6F");
    BOOST_TEST(bq::base_encoded_size<bq::base16>(3, {.pad = true}) == 6);
}

BOOST_AUTO_TEST_CASE(base16_decodes_either_case) {
    BOOST_TEST(decoded<bq::base16>("") == "");
    BOOST_TEST(decoded<bq::base16>("66") == "f");
    BOOST_TEST(decoded<bq::base16>("666F6F626172") == "foobar");
    BOOST_TEST(decoded<bq::base16>("666f6f626172") == "foobar");
    BOOST_TEST(decoded<bq::base16>("66 6f\n6F") == "foo");
    BOOST_TEST(lazily_decoded<bq::base16>(std::string_view("666f6F")) == "foo");
}

BOOST_AUTO_TEST_CASE(base16_decode_rejects_bad_input) {
    BOOST_TEST(decoded<bq::base16>("666") == "incomplete_group at 2");
    BOOST_TEST(decoded<bq::base16>("6") == "incomplete_group at 0");
    BOOST_TEST(decoded<bq::base16>("66=") == "invalid_character at 2");
    BOOST_TEST(decoded<bq::base16>("6=") == "invalid_character at 1");
    BOOST_TEST(decoded<bq::base16>("6g") == "invalid_character at 1");
    BOOST_TEST(lazily_decoded<bq::base16>(std::string_view("666")) == "incomplete_group at 2");
}

BOOST_AUTO_TEST_CASE(base16_round_trips_every_byte_value) {
    std::vector<unsigned char> bytes(256);
    std::iota(bytes.begin(), bytes.end(), static_cast<unsigned char>(0));
    auto const text = encoded<bq::base16>(bytes);
    BOOST_TEST(text.substr(0, 8) == "00010203");
    BOOST_TEST(text.substr(text.size() - 4) == "FEFF");
    BOOST_TEST(decoded<bq::base16>(text) ==
               std::string(reinterpret_cast<char const*>(bytes.data()), bytes.size()));
}

BOOST_AUTO_TEST_CASE(user_defined_base64url_encodes_and_decodes) {
    std::array const bytes{std::byte{0xFB}, std::byte{0xFF}, std::byte{0xBF}};
    BOOST_TEST(encoded<base64url>(bytes) == "-_-_");
    BOOST_TEST(encoded<base64url>(std::span(bytes).first(2), {.pad = true}) == "-_8=");
    BOOST_TEST(decoded<base64url>("-_-_") == "\xFB\xFF\xBF");
    BOOST_TEST(decoded<base64url>("-_8=") == "\xFB\xFF");
    BOOST_TEST(decoded<base64url>("+/8") == "invalid_character at 0");
    BOOST_TEST(lazily_decoded<base64url>(std::string_view("-_8")) == "\xFB\xFF");
}

BOOST_AUTO_TEST_CASE(user_defined_base32_follows_rfc_4648_vectors) {
    using namespace std::string_view_literals;
    bq::base_encode_options const padded{.pad = true};
    BOOST_TEST(encoded<base32>("f"sv, padded) == "MY======");
    BOOST_TEST(encoded<base32>("fo"sv, padded) == "MZXQ====");
    BOOST_TEST(encoded<base32>("foo"sv, padded) == "MZXW6===");
    BOOST_TEST(encoded<base32>("foob"sv, padded) == "MZXW6YQ=");
    BOOST_TEST(encoded<base32>("fooba"sv, padded) == "MZXW6YTB");
    BOOST_TEST(encoded<base32>("foobar"sv, padded) == "MZXW6YTBOI======");
    BOOST_TEST(encoded<base32>("foobar"sv) == "MZXW6YTBOI");
    for (auto text : {"MY======", "MZXQ====", "MZXW6===", "MZXW6YQ=", "MZXW6YTB",
                      "MZXW6YTBOI======", "MZXW6YTBOI"}) {
        BOOST_TEST(encoded<base32>(decoded<base32>(text),
                                   {.pad = text[std::strlen(text) - 1] == '='}) == text);
    }
    BOOST_TEST(decoded<base32>("MZXW6YTBOI") == "foobar");
    BOOST_TEST(decoded<base32>("M") == "incomplete_group at 0");
    BOOST_TEST(decoded<base32>("MZX") == "incomplete_group at 2");
    BOOST_TEST(decoded<base32>("MZXW6Y") == "incomplete_group at 5");
    BOOST_TEST(decoded<base32>("MZ======") == "nonzero_pad_bits at 1");
    BOOST_TEST(decoded<base32>("MY=====") == "invalid_padding at 7");
}

BOOST_AUTO_TEST_CASE(user_defined_base2_spells_bits) {
    using namespace std::string_view_literals;
    BOOST_TEST(encoded<base2>("A"sv) == "01000001");
    BOOST_TEST(decoded<base2>("01000001 01000010") == "AB");
    BOOST_TEST(decoded<base2>("0100000") == "incomplete_group at 6");
}

BOOST_AUTO_TEST_CASE(lazy_and_eager_encoding_match_a_bitwise_reference) {
    check_encoding_matches_reference<bq::base64>();
    check_encoding_matches_reference<bq::base16>();
    check_encoding_matches_reference<base64url>();
    check_encoding_matches_reference<base32>();
    check_encoding_matches_reference<base2>();
}

BOOST_AUTO_TEST_CASE(eager_encode_accepts_every_byte_element_type) {
    std::array const bytes{std::byte{0xFB}, std::byte{0xFF}, std::byte{0x00}};
    std::array const unsigned_chars{static_cast<unsigned char>(0xFB),
                                    static_cast<unsigned char>(0xFF),
                                    static_cast<unsigned char>(0)};
    std::array const signed_chars{static_cast<signed char>(-5), static_cast<signed char>(-1),
                                  static_cast<signed char>(0)};
    BOOST_TEST(eagerly_encoded<bq::base64>(bytes) == "+/8A");
    BOOST_TEST(eagerly_encoded<bq::base64>(unsigned_chars) == "+/8A");
    BOOST_TEST(eagerly_encoded<bq::base64>(signed_chars) == "+/8A");
    BOOST_TEST(eagerly_encoded<bq::base64>(std::string("\xFB\xFF\x00", 3)) == "+/8A");
}

BOOST_AUTO_TEST_CASE(eager_encode_reports_a_full_bounded_sink) {
    using namespace std::string_view_literals;
    auto const full = [](std::string_view bytes, std::size_t capacity,
                         bq::base_encode_options options = {}) {
        std::string text(capacity, '.');
        auto const result = bq::base_encode<bq::base64>(bytes, std::span(text), options);
        BOOST_TEST(!result.has_value());
        BOOST_TEST((result.error().errc == bq::base_encode_errc::sink_full));
        return std::pair{text, result.error().offset};
    };
    BOOST_TEST((full("foobar"sv, 5) == std::pair{std::string("Zm9vY"), std::size_t{3}}));
    BOOST_TEST((full("foobar"sv, 0) == std::pair{std::string(), std::size_t{0}}));
    BOOST_TEST((full("foobar"sv, 4, {.line_length = 4}) ==
                std::pair{std::string("Zm9v"), std::size_t{3}}));
    BOOST_TEST(
        (full("foob"sv, 5, {.pad = true}) == std::pair{std::string("Zm9vY"), std::size_t{3}}));
    BOOST_TEST(
        (full("foob"sv, 7, {.pad = true}) == std::pair{std::string("Zm9vYg="), std::size_t{3}}));
    BOOST_TEST((full("foobar"sv, 5, {.line_length = 4, .line_break = bq::base_line_break::crlf}) ==
                std::pair{std::string("Zm9v\r"), std::size_t{3}}));
    std::list<char> unsized(5, '.');
    auto const result = bq::base_encode<bq::base64>("foobar"sv, unsized);
    BOOST_TEST(
        (!result && result.error() == bq::base_encode_error{bq::base_encode_errc::sink_full, 3}));
    BOOST_TEST(std::string(unsized.begin(), unsized.end()) == "Zm9vY");
}

BOOST_AUTO_TEST_CASE(eager_encode_of_empty_input_writes_nothing) {
    std::array<char, 0> text{};
    auto const result = bq::base_encode<bq::base64>(std::string_view(), text, {.pad = true});
    BOOST_TEST((result && *result == text.end()));
}

BOOST_AUTO_TEST_SUITE_END()
