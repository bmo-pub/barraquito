#pragma once

#include <bq/format/cbor/detail/codec.hpp>
#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/names.hpp>
#include <bq/format/detail/binary/number.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// ADR 0024, 0026, 0030.
namespace bq::format::cbor::detail {

namespace names {

using namespace binary::names;

inline constexpr std::array<width_name, 4> negative_types = {
    {{"nint8", 1}, {"nint16", 2}, {"nint32", 4}, {"nint64", 8}}};

} // namespace names

struct interop_names {
    static constexpr bool has_bignum = true;
    static constexpr std::string_view string = names::types::string;
    static constexpr std::string_view binary = names::types::binary;
    static constexpr std::string_view bignum = names::types::bignum;

    static std::string_view scalar_type(binary::item_head const& head) noexcept {
        using binary::item_kind;
        if (head.kind != item_kind::unsigned_integer && head.kind != item_kind::negative_integer) {
            return names::constant_type<codec>(head);
        }
        if (head.width == codec::shortest(head.kind, head.argument).width) {
            return names::types::integer;
        }
        return names::name_of_width(head.kind == item_kind::unsigned_integer
                                        ? names::unsigned_types
                                        : names::negative_types,
                                    head.width);
    }

    static bool scalar_head(std::string_view type, std::string_view text, binary::item_head& head) {
        using binary::item_kind;
        if (type == names::types::integer) {
            auto const value = binary::parse_integer(text);
            if (value) {
                head = codec::shortest(value->kind(), value->magnitude);
            }
            return value.has_value();
        }
        if (auto const width = names::width_of_name(names::unsigned_types, type); width != 0) {
            return sized_integer(item_kind::unsigned_integer, width, text, head);
        }
        if (auto const width = names::width_of_name(names::negative_types, type); width != 0) {
            return sized_integer(item_kind::negative_integer, width, text, head);
        }
        return names::constant_head<codec>(type, text, head);
    }

    static bool is_extension(std::size_t, std::string_view text) noexcept {
        std::uint64_t tag;
        return binary::parse_decimal(text, tag);
    }

    static bool takes_extensions(std::string_view) noexcept { return true; }

private:
    static bool sized_integer(binary::item_kind kind, std::uint8_t width, std::string_view text,
                              binary::item_head& head) {
        auto const value = binary::parse_integer(text);
        if (!value || value->kind() != kind || !names::fits_unsigned(value->magnitude, width)) {
            return false;
        }
        head = {kind, value->magnitude, width};
        return true;
    }
};

} // namespace bq::format::cbor::detail
