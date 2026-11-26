#pragma once

#include <bq/format/detail/binary/item_head.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

namespace bq::detail::format::binary {

// The value is `magnitude` when not negative, else -1 - magnitude.
struct signed_integer {
    bool negative = false;
    std::uint64_t magnitude = 0;

    static constexpr signed_integer of(std::int64_t value) noexcept {
        return value < 0 ? signed_integer{true, static_cast<std::uint64_t>(-1 - value)}
                         : signed_integer{false, static_cast<std::uint64_t>(value)};
    }

    static constexpr signed_integer of(item_head const& head) noexcept {
        return {head.kind == item_kind::negative_integer, head.argument};
    }

    constexpr item_kind kind() const noexcept {
        return negative ? item_kind::negative_integer : item_kind::unsigned_integer;
    }

    friend constexpr bool operator==(signed_integer const&, signed_integer const&) = default;
};

// -18446744073709551616 has 21 characters.
inline constexpr std::size_t max_integer_text_size = 21;

using integer_text_buffer = std::array<char, max_integer_text_size>;

inline std::string_view integer_text(signed_integer value, integer_text_buffer& buffer) noexcept {
    if (!value.negative) {
        auto const end =
            std::to_chars(buffer.data(), buffer.data() + buffer.size(), value.magnitude).ptr;
        return {buffer.data(), end};
    }
    if (value.magnitude == UINT64_MAX) {
        return "-18446744073709551616";
    }
    buffer[0] = '-';
    auto const end =
        std::to_chars(buffer.data() + 1, buffer.data() + buffer.size(), value.magnitude + 1).ptr;
    return {buffer.data(), end};
}

// `0`, or an optional `-` and digits without a leading zero.
constexpr bool is_canonical_decimal(std::string_view text) noexcept {
    auto const digits = text.starts_with('-') ? text.substr(1) : text;
    if (digits.empty() ||
        !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; })) {
        return false;
    }
    return digits.front() != '0' || text == "0";
}

template <class T>
    requires std::is_integral_v<T>
bool parse_decimal(std::string_view text, T& value) noexcept {
    if (!is_canonical_decimal(text)) {
        return false;
    }
    auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size();
}

// RFC 8949 Appendix D.
inline float half_to_float(std::uint16_t bits) noexcept {
    int const exponent = (bits >> 10) & 0x1F;
    int const mantissa = bits & 0x3FF;
    float value;
    if (exponent == 0) {
        value = std::ldexp(static_cast<float>(mantissa), -24);
    } else if (exponent != 31) {
        value = std::ldexp(static_cast<float>(mantissa + 1024), exponent - 25);
    } else {
        value = mantissa == 0 ? INFINITY : NAN;
    }
    return (bits & 0x8000) != 0 ? -value : value;
}

// Round to nearest even; a finite value that rounds beyond 65504 is out of range.
inline std::optional<std::uint16_t> float_to_half(float value) noexcept {
    auto const bits = std::bit_cast<std::uint32_t>(value);
    auto const sign = static_cast<std::uint16_t>(bits >> 16 & 0x8000);
    auto const exponent = static_cast<int>(bits >> 23 & 0xFF);
    auto const mantissa = bits & 0x7FFFFF;
    if (exponent == 0xFF) {
        return static_cast<std::uint16_t>(sign | 0x7C00 | (mantissa != 0 ? 0x200 : 0));
    }
    auto const rounded = [](std::uint32_t significand, int shift) {
        auto const kept = significand >> shift;
        auto const rest = significand & ((std::uint32_t{1} << shift) - 1);
        auto const half = std::uint32_t{1} << (shift - 1);
        return rest > half || (rest == half && (kept & 1) != 0) ? kept + 1 : kept;
    };
    int const half_exponent = exponent - 127 + 15;
    std::uint32_t magnitude;
    if (half_exponent <= 0) {
        int const shift = 14 - half_exponent;
        magnitude = exponent == 0 || shift > 24 ? 0 : rounded(mantissa | 0x800000, shift);
    } else {
        magnitude = static_cast<std::uint32_t>(half_exponent) << 10 | mantissa >> 13;
        magnitude = rounded(magnitude << 13 | (mantissa & 0x1FFF), 13);
    }
    if (magnitude >= 0x7C00) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(sign | magnitude);
}

template <class T>
bool parse_finite(std::string_view text, T& value) {
    if (text.empty() || text.front() == '+') {
        return false;
    }
    if constexpr (requires(char const* first, T& out) { std::from_chars(first, first, out); }) {
        auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc() && end == text.data() + text.size() && std::isfinite(value);
    } else {
        // libc++ 19 has no floating-point std::from_chars.
        if (text.find_first_not_of("0123456789+-.eE") != std::string_view::npos) {
            return false;
        }
        std::istringstream stream{std::string(text)};
        stream.imbue(std::locale::classic());
        stream >> value;
        return stream && stream.peek() == std::char_traits<char>::eof() && std::isfinite(value);
    }
}

// Text to the bits of a float of `width` bytes (2, 4 or 8): shortest `std::to_chars` text, `inf`,
// `-inf` or `nan`. A value beyond the width's range has no bits.
inline std::optional<std::uint64_t> float_bits(std::string_view text, std::uint8_t width) {
    auto const bits_of = [width](auto value) -> std::optional<std::uint64_t> {
        if (width == 2) {
            return float_to_half(static_cast<float>(value));
        }
        if (width == 4) {
            return std::bit_cast<std::uint32_t>(static_cast<float>(value));
        }
        return std::bit_cast<std::uint64_t>(static_cast<double>(value));
    };
    if (text == "inf") {
        return bits_of(std::numeric_limits<double>::infinity());
    }
    if (text == "-inf") {
        return bits_of(-std::numeric_limits<double>::infinity());
    }
    if (text == "nan") {
        return bits_of(std::numeric_limits<double>::quiet_NaN());
    }
    if (width == 8) {
        double value;
        return parse_finite(text, value) ? bits_of(value) : std::nullopt;
    }
    float value;
    return parse_finite(text, value) ? bits_of(value) : std::nullopt;
}

// Enough for the shortest text of any double, such as -2.2250738585072014e-308.
inline constexpr std::size_t max_float_text_size = 32;

using float_text_buffer = std::array<char, max_float_text_size>;

// `width` is the source width in bytes (2, 4 or 8); `bits` holds that many low bytes.
inline std::string_view float_text(std::uint64_t bits, std::uint8_t width,
                                   float_text_buffer& buffer) noexcept {
    auto const shortest = [&](auto value) -> std::string_view {
        if (std::isnan(value)) {
            return "nan";
        }
        auto const end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value).ptr;
        return {buffer.data(), end};
    };
    switch (width) {
    case 2:
        return shortest(half_to_float(static_cast<std::uint16_t>(bits)));
    case 4:
        return shortest(std::bit_cast<float>(static_cast<std::uint32_t>(bits)));
    default:
        return shortest(std::bit_cast<double>(bits));
    }
}

// Big-endian magnitude bytes to decimal: the value is `magnitude` when not negative, else
// -1 - magnitude.
inline void big_integer_text(bool negative, std::string_view magnitude, std::string& out) {
    std::vector<std::uint8_t> number(magnitude.begin(), magnitude.end());
    if (negative) {
        auto at = number.rbegin();
        for (; at != number.rend() && *at == 0xFF; ++at) {
            *at = 0;
        }
        if (at == number.rend()) {
            number.insert(number.begin(), 1);
        } else {
            ++*at;
        }
    }
    constexpr std::uint64_t chunk = 1'000'000'000;
    auto first = std::ranges::find_if(number, [](std::uint8_t byte) { return byte != 0; });
    out.clear();
    while (first != number.end()) {
        std::uint64_t remainder = 0;
        for (auto at = first; at != number.end(); ++at) {
            auto const value = remainder << 8 | *at;
            *at = static_cast<std::uint8_t>(value / chunk);
            remainder = value % chunk;
        }
        first = std::find_if(first, number.end(), [](std::uint8_t byte) { return byte != 0; });
        for (int digit = 0; digit < 9 && (remainder != 0 || first != number.end()); ++digit) {
            out.push_back(static_cast<char>('0' + remainder % 10));
            remainder /= 10;
        }
    }
    if (out.empty()) {
        out.push_back('0');
    }
    if (negative) {
        out.push_back('-');
    }
    std::ranges::reverse(out);
}

// Canonical decimal text to shortest big-endian magnitude bytes, with the sign as in
// `big_integer_text`.
inline bool parse_big_integer(std::string_view text, bool& negative, std::string& magnitude) {
    if (!is_canonical_decimal(text)) {
        return false;
    }
    negative = text.starts_with('-');
    auto const digits = text.substr(negative ? 1 : 0);
    std::vector<std::uint8_t> little;
    for (std::size_t at = 0; at < digits.size();) {
        auto const size = at == 0 && digits.size() % 9 != 0 ? digits.size() % 9 : 9;
        std::uint64_t carry = 0;
        std::uint64_t scale = 1;
        for (auto const c : digits.substr(at, size)) {
            carry = carry * 10 + static_cast<std::uint64_t>(c - '0');
            scale *= 10;
        }
        at += size;
        for (auto& byte : little) {
            auto const value = byte * scale + carry;
            byte = static_cast<std::uint8_t>(value & 0xFF);
            carry = value >> 8;
        }
        for (; carry != 0; carry >>= 8) {
            little.push_back(static_cast<std::uint8_t>(carry & 0xFF));
        }
    }
    if (negative) {
        auto at = little.begin();
        for (; *at == 0; ++at) {
            *at = 0xFF;
        }
        --*at;
        while (!little.empty() && little.back() == 0) {
            little.pop_back();
        }
    }
    magnitude.assign(little.rbegin(), little.rend());
    return true;
}

// Canonical decimal text in -2^64 ... 2^64 - 1.
inline std::optional<signed_integer> parse_integer(std::string_view text) {
    signed_integer value;
    std::string bytes;
    if (!parse_big_integer(text, value.negative, bytes) || bytes.size() > 8) {
        return std::nullopt;
    }
    for (auto const byte : bytes) {
        value.magnitude = value.magnitude << 8 | static_cast<std::uint8_t>(byte);
    }
    return value;
}

inline std::string_view scalar_text(item_head const& head, integer_text_buffer& integers,
                                    float_text_buffer& floats) noexcept {
    switch (head.kind) {
    case item_kind::unsigned_integer:
    case item_kind::negative_integer:
        return integer_text(signed_integer::of(head), integers);
    case item_kind::floating:
        return float_text(head.argument, head.width, floats);
    case item_kind::boolean:
        return head.argument != 0 ? "true" : "false";
    case item_kind::simple:
        return integer_text({false, head.argument}, integers);
    default:
        return {};
    }
}

} // namespace bq::detail::format::binary
