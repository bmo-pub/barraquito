#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/number.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// ADR 0024, 0026, 0030.
namespace bq::format::detail::binary {

inline constexpr std::uint64_t positive_bignum_tag = 2;
inline constexpr std::uint64_t negative_bignum_tag = 3;

inline constexpr char tag_separator = ',';

namespace names {

namespace types {
inline constexpr std::string_view string = "str";
inline constexpr std::string_view integer = "int";
inline constexpr std::string_view bignum = "bignum";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view null = "null";
inline constexpr std::string_view undefined = "undefined";
inline constexpr std::string_view simple = "simple";
inline constexpr std::string_view binary = "bin";
} // namespace types

struct width_name {
    std::string_view name;
    std::uint8_t width;
};

inline constexpr std::array<width_name, 4> unsigned_types = {
    {{"uint8", 1}, {"uint16", 2}, {"uint32", 4}, {"uint64", 8}}};
inline constexpr std::array<width_name, 3> float_types = {
    {{"float16", 2}, {"float32", 4}, {"float64", 8}}};

template <std::size_t N>
constexpr std::string_view name_of_width(std::array<width_name, N> const& names,
                                         std::uint8_t width) noexcept {
    for (auto const& entry : names) {
        if (entry.width == width) {
            return entry.name;
        }
    }
    return {};
}

template <std::size_t N>
constexpr std::uint8_t width_of_name(std::array<width_name, N> const& names,
                                     std::string_view name) noexcept {
    for (auto const& entry : names) {
        if (entry.name == name) {
            return entry.width;
        }
    }
    return 0;
}

constexpr bool fits_unsigned(std::uint64_t magnitude, std::uint8_t width) noexcept {
    return width >= 8 || magnitude >> (8 * width) == 0;
}

// Floats, booleans, null, undefined and simple values.
template <head_codec Codec>
std::string_view constant_type(item_head const& head) noexcept {
    switch (head.kind) {
    case item_kind::floating:
        return name_of_width(float_types, head.width);
    case item_kind::boolean:
        return types::boolean;
    case item_kind::undefined:
        if constexpr (Codec::has_undefined_and_simple) {
            return types::undefined;
        }
        break;
    case item_kind::simple:
        if constexpr (Codec::has_undefined_and_simple) {
            return types::simple;
        }
        break;
    default:
        break;
    }
    return types::null;
}

template <head_codec Codec>
bool constant_head(std::string_view type, std::string_view text, item_head& head) {
    if (auto const width = width_of_name(float_types, type);
        width != 0 && std::ranges::find(Codec::float_widths, width) != Codec::float_widths.end()) {
        auto const bits = float_bits(text, width);
        head = {item_kind::floating, bits.value_or(0), width};
        return bits.has_value();
    }
    if (type == types::boolean) {
        head = {item_kind::boolean, text == "true" ? 1u : 0u};
        return text == "true" || text == "false";
    }
    if (type == types::null) {
        head = {item_kind::null};
        return text.empty();
    }
    if constexpr (Codec::has_undefined_and_simple) {
        if (type == types::undefined) {
            head = {item_kind::undefined};
            return text.empty();
        }
        if (type == types::simple) {
            std::uint64_t value = 0;
            bool const valid =
                parse_decimal(text, value) && (value < 20 || (value >= 32 && value <= 255));
            head = {item_kind::simple, value};
            return valid;
        }
    }
    return false;
}

} // namespace names

} // namespace bq::format::detail::binary
