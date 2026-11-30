#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/names.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/ubjson/detail/codec.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

// ADR 0024, 0030, 0038.
namespace bq::format::ubjson::detail {

namespace names {

using namespace binary::names;

struct marker_name {
    std::string_view name;
    std::uint8_t marker;
};

inline constexpr std::array<marker_name, 5> integer_types = {{{"int8", markers::int8},
                                                              {"uint8", markers::uint8},
                                                              {"int16", markers::int16},
                                                              {"int32", markers::int32},
                                                              {"int64", markers::int64}}};

namespace types {
using namespace binary::names::types;
inline constexpr std::string_view high_precision = "highprec";
inline constexpr std::string_view character = "char";
} // namespace types

inline constexpr std::array<marker_name, 7> packed_types = {{{"[int8]", markers::int8},
                                                             {"[int16]", markers::int16},
                                                             {"[int32]", markers::int32},
                                                             {"[int64]", markers::int64},
                                                             {"[float32]", markers::float32},
                                                             {"[float64]", markers::float64},
                                                             {"[char]", markers::character}}};

} // namespace names

struct interop_names {
    static constexpr bool has_bignum = false;
    static constexpr std::string_view string = names::types::string;
    static constexpr std::string_view binary = names::types::binary;
    static constexpr std::string_view bignum = names::types::bignum;

    static std::string_view text_type(binary::item_head const& head) noexcept {
        switch (head.subtype) {
        case markers::high_precision:
            return names::types::high_precision;
        case markers::character:
            return names::types::character;
        default:
            return {};
        }
    }

    static std::string_view byte_string_type(binary::item_head const& head) noexcept {
        for (auto const& entry : names::packed_types) {
            if (entry.marker == head.subtype) {
                return entry.name;
            }
        }
        return names::types::binary;
    }

    static std::string_view scalar_type(binary::item_head const& head) noexcept {
        using binary::item_kind;
        if (head.kind != item_kind::unsigned_integer && head.kind != item_kind::negative_integer) {
            return names::constant_type<codec>(head);
        }
        auto const shortest = codec::shortest(head.kind, head.argument);
        if (head.width == shortest.width && head.signed_format == shortest.signed_format) {
            return names::types::integer;
        }
        auto const marker = integer_marker(head.width, head.signed_format);
        for (auto const& entry : names::integer_types) {
            if (entry.marker == marker) {
                return entry.name;
            }
        }
        return {};
    }

    static bool scalar_head(std::string_view type, std::string_view text, binary::item_head& head) {
        if (type == names::types::integer) {
            auto const value = binary::parse_integer(text);
            if (!value || !fits(*value, 8, true)) {
                return false;
            }
            head = codec::shortest(value->kind(), value->magnitude);
            return true;
        }
        for (auto const& entry : names::integer_types) {
            if (entry.name == type) {
                auto const info = value_marker_of(entry.marker);
                auto const value = binary::parse_integer(text);
                if (!value || !fits(*value, info.width, info.signed_format)) {
                    return false;
                }
                head = {value->kind(), value->magnitude, info.width};
                head.signed_format = info.signed_format;
                return true;
            }
        }
        if (type == names::types::high_precision) {
            head = {binary::item_kind::text_string, text.size()};
            head.subtype = markers::high_precision;
            return is_json_number(text);
        }
        if (type == names::types::character) {
            head = {binary::item_kind::text_string, 1};
            head.subtype = markers::character;
            return text.size() == 1 && is_ascii(text);
        }
        for (auto const& entry : names::packed_types) {
            if (entry.name == type) {
                auto const width = value_marker_of(entry.marker).width;
                head = {binary::item_kind::byte_string, text.size() / width};
                head.subtype = entry.marker;
                return text.size() % width == 0 &&
                       (entry.marker != markers::character || is_ascii(text));
            }
        }
        return names::constant_head<codec>(type, text, head);
    }

    static bool is_extension(std::size_t, std::string_view) noexcept { return false; }

    static bool takes_extensions(std::string_view) noexcept { return false; }

private:
    static bool fits(binary::signed_integer value, std::uint8_t width,
                     bool signed_format) noexcept {
        if (!signed_format) {
            return !value.negative && binary::names::fits_unsigned(value.magnitude, width);
        }
        return binary::names::fits_unsigned(value.magnitude, width) &&
               value.magnitude >> (8 * width - 1) == 0;
    }
};

} // namespace bq::format::ubjson::detail
