#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/names.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/msgpack/detail/codec.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// ADR 0024, 0026, 0030.
namespace bq::format::msgpack::detail {

namespace names {

using namespace binary::names;

inline constexpr std::array<width_name, 4> signed_types = {
    {{"int8", 1}, {"int16", 2}, {"int32", 4}, {"int64", 8}}};

} // namespace names

struct interop_names {
    static constexpr bool has_bignum = false;
    static constexpr std::string_view string = names::types::string;
    static constexpr std::string_view binary = names::types::binary;
    static constexpr std::string_view bignum = {};

    static std::string_view scalar_type(binary::item_head const& head) noexcept {
        using binary::item_kind;
        if (head.kind != item_kind::unsigned_integer && head.kind != item_kind::negative_integer) {
            return names::constant_type<codec>(head);
        }
        bool const signed_format = head.kind == item_kind::negative_integer || head.signed_format;
        if ((head.kind == item_kind::negative_integer || !head.signed_format) &&
            head.width == codec::shortest(head.kind, head.argument).width) {
            return names::types::integer;
        }
        return names::name_of_width(signed_format ? names::signed_types : names::unsigned_types,
                                    head.width);
    }

    static bool scalar_head(std::string_view type, std::string_view text, binary::item_head& head) {
        if (type == names::types::integer) {
            auto const value = binary::parse_integer(text);
            if (!value || (value->negative && value->magnitude > max_signed(8))) {
                return false;
            }
            head = codec::shortest(value->kind(), value->magnitude);
            return true;
        }
        if (auto const width = names::width_of_name(names::unsigned_types, type); width != 0) {
            return sized_integer(false, width, text, head);
        }
        if (auto const width = names::width_of_name(names::signed_types, type); width != 0) {
            return sized_integer(true, width, text, head);
        }
        return names::constant_head<codec>(type, text, head);
    }

    // ADR 0024: one `$bq:x`, an ext type in -128 … 127, only on `bin`.
    static bool is_extension(std::size_t position, std::string_view text) noexcept {
        std::int8_t ext_type;
        return position == 0 && binary::parse_decimal(text, ext_type);
    }

    static bool takes_extensions(std::string_view type) noexcept { return type == binary; }

private:
    static constexpr std::uint64_t max_signed(std::uint8_t width) noexcept {
        return (std::uint64_t{1} << (8 * width - 1)) - 1;
    }

    static bool sized_integer(bool signed_format, std::uint8_t width, std::string_view text,
                              binary::item_head& head) {
        auto const value = binary::parse_integer(text);
        if (!value) {
            return false;
        }
        bool const fits = signed_format
                              ? value->magnitude <= max_signed(width)
                              : !value->negative && names::fits_unsigned(value->magnitude, width);
        head = {value->kind(), value->magnitude, width};
        head.signed_format = signed_format;
        return fits;
    }
};

} // namespace bq::format::msgpack::detail
