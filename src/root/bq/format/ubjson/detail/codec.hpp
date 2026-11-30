#pragma once

#include <bq/format/detail/binary/endian.hpp>
#include <bq/format/detail/binary/item_head.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>

namespace bq::format::ubjson::detail {

namespace binary = bq::format::detail::binary;

namespace markers {
inline constexpr std::uint8_t null = 'Z';
inline constexpr std::uint8_t no_op = 'N';
inline constexpr std::uint8_t true_value = 'T';
inline constexpr std::uint8_t false_value = 'F';
inline constexpr std::uint8_t int8 = 'i';
inline constexpr std::uint8_t uint8 = 'U';
inline constexpr std::uint8_t int16 = 'I';
inline constexpr std::uint8_t int32 = 'l';
inline constexpr std::uint8_t int64 = 'L';
inline constexpr std::uint8_t float32 = 'd';
inline constexpr std::uint8_t float64 = 'D';
inline constexpr std::uint8_t high_precision = 'H';
inline constexpr std::uint8_t character = 'C';
inline constexpr std::uint8_t string = 'S';
inline constexpr std::uint8_t array_begin = '[';
inline constexpr std::uint8_t array_end = ']';
inline constexpr std::uint8_t object_begin = '{';
inline constexpr std::uint8_t object_end = '}';
inline constexpr std::uint8_t type = '$';
inline constexpr std::uint8_t count = '#';
} // namespace markers

inline constexpr std::uint8_t untyped = 0;

enum class marker_kind { none, constant, integer, floating, character, string, container };

// `width`: the bytes after the marker; exact for fixed-width values, at least for the others.
struct value_marker {
    std::uint8_t marker;
    marker_kind kind;
    std::uint8_t width;
    bool signed_format;
};

inline constexpr std::array<value_marker, 15> value_markers = {{
    {markers::null, marker_kind::constant, 0, false},
    {markers::true_value, marker_kind::constant, 0, false},
    {markers::false_value, marker_kind::constant, 0, false},
    {markers::int8, marker_kind::integer, 1, true},
    {markers::uint8, marker_kind::integer, 1, false},
    {markers::int16, marker_kind::integer, 2, true},
    {markers::int32, marker_kind::integer, 4, true},
    {markers::int64, marker_kind::integer, 8, true},
    {markers::float32, marker_kind::floating, 4, true},
    {markers::float64, marker_kind::floating, 8, true},
    {markers::character, marker_kind::character, 1, false},
    {markers::high_precision, marker_kind::string, 1, false},
    {markers::string, marker_kind::string, 1, false},
    {markers::array_begin, marker_kind::container, 1, false},
    {markers::object_begin, marker_kind::container, 1, false},
}};

constexpr value_marker value_marker_of(std::uint8_t marker) noexcept {
    for (auto const& entry : value_markers) {
        if (entry.marker == marker) {
            return entry;
        }
    }
    return {marker, marker_kind::none, 0, false};
}

// Only one-byte integers come in both signednesses.
constexpr std::uint8_t integer_marker(std::uint8_t width, bool signed_format) noexcept {
    for (auto const& entry : value_markers) {
        if (entry.kind == marker_kind::integer && entry.width == width &&
            (width != 1 || entry.signed_format == signed_format)) {
            return entry.marker;
        }
    }
    return markers::int64;
}

constexpr bool is_integer_marker(std::uint8_t marker) noexcept {
    return value_marker_of(marker).kind == marker_kind::integer;
}

// A `$` type: any value marker other than `N`.
constexpr bool is_type_marker(std::uint8_t marker) noexcept {
    return value_marker_of(marker).kind != marker_kind::none;
}

// A `$` type whose elements are one fixed-width value each.
constexpr bool is_packed_type(std::uint8_t type) noexcept {
    auto const kind = value_marker_of(type).kind;
    return kind == marker_kind::integer || kind == marker_kind::floating ||
           kind == marker_kind::character;
}

constexpr std::size_t first_non_ascii(std::string_view text) noexcept {
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (static_cast<std::uint8_t>(text[at]) > 0x7F) {
            return at;
        }
    }
    return text.size();
}

constexpr bool is_ascii(std::string_view text) noexcept {
    return first_non_ascii(text) == text.size();
}

// `-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?`
constexpr bool is_json_number(std::string_view text) noexcept {
    std::size_t at = 0;
    auto const digits = [&] {
        auto const first = at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
            ++at;
        }
        return at - first;
    };
    if (at < text.size() && text[at] == '-') {
        ++at;
    }
    auto const integer_first = at;
    auto const integer_digits = digits();
    if (integer_digits == 0 || (integer_digits > 1 && text[integer_first] == '0')) {
        return false;
    }
    if (at < text.size() && text[at] == '.') {
        ++at;
        if (digits() == 0) {
            return false;
        }
    }
    if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
        ++at;
        if (at < text.size() && (text[at] == '+' || text[at] == '-')) {
            ++at;
        }
        if (digits() == 0) {
            return false;
        }
    }
    return at == text.size();
}

struct codec {
    static constexpr bool has_tags = false;
    static constexpr bool has_indefinite = false;
    static constexpr bool has_undefined_and_simple = false;
    static constexpr bool has_key_markers = false;
    static constexpr bool has_text_keys_only = true;
    static constexpr std::uint64_t max_size = std::numeric_limits<std::int64_t>::max();
    static constexpr std::array<std::uint8_t, 2> float_widths = {4, 8};

    template <class Source>
    static binary::decode_status decode(Source& source, binary::item_head& head) {
        std::uint8_t marker;
        if (!source.take(marker)) {
            return binary::decode_status::unexpected_end;
        }
        return decode_value(source, marker, head);
    }

    // The data of a scalar after its marker; strings stop at their length.
    template <class Source>
    static binary::decode_status decode_value(Source& source, std::uint8_t marker,
                                              binary::item_head& head) {
        using binary::decode_status;
        using binary::item_kind;
        head = {};
        switch (marker) {
        case markers::null:
            head.kind = item_kind::null;
            return decode_status::ok;
        case markers::true_value:
        case markers::false_value:
            head.kind = item_kind::boolean;
            head.argument = marker == markers::true_value;
            return decode_status::ok;
        case markers::float32:
        case markers::float64:
            head.kind = item_kind::floating;
            head.width = value_marker_of(marker).width;
            return binary::load_big(source, head.width, head.argument)
                       ? decode_status::ok
                       : decode_status::unexpected_end;
        case markers::string:
        case markers::high_precision:
            head.kind = item_kind::text_string;
            head.subtype = marker == markers::string ? binary::no_subtype : marker;
            return decode_length(source, head.argument);
        case markers::character:
            head.kind = item_kind::text_string;
            head.subtype = marker;
            head.argument = 1;
            return decode_status::ok;
        case markers::array_begin:
        case markers::object_begin:
            head.kind = marker == markers::array_begin ? item_kind::array : item_kind::map;
            head.indefinite = true;
            return decode_status::ok;
        case markers::array_end:
        case markers::object_end:
            head =
                binary::end_head(marker == markers::object_end ? item_kind::map : item_kind::array);
            return decode_status::ok;
        default:
            if (is_integer_marker(marker)) {
                return decode_integer(source, marker, head);
            }
            return decode_status::syntax;
        }
    }

    // A length or a count: one integer value with its marker, not negative.
    template <class Source>
    static binary::decode_status decode_length(Source& source, std::uint64_t& length) {
        using binary::decode_status;
        std::uint8_t marker;
        if (!source.take(marker)) {
            return decode_status::unexpected_end;
        }
        if (!is_integer_marker(marker)) {
            return decode_status::syntax;
        }
        binary::item_head head;
        auto const status = decode_integer(source, marker, head);
        if (status != decode_status::ok) {
            return status;
        }
        if (head.kind == binary::item_kind::negative_integer) {
            return decode_status::syntax;
        }
        length = head.argument;
        return decode_status::ok;
    }

    static binary::item_head shortest(binary::item_kind kind, std::uint64_t argument) noexcept {
        auto const width = shortest_width(kind, argument);
        binary::item_head head{kind, argument, width};
        head.signed_format = !(width == 1 && kind != binary::item_kind::negative_integer &&
                               argument > std::numeric_limits<std::int8_t>::max());
        return head;
    }

    template <class Sink>
    static bool encode(Sink& sink, binary::item_head const& head) {
        using binary::item_kind;
        switch (head.kind) {
        case item_kind::boolean:
            return sink.put(head.argument != 0 ? markers::true_value : markers::false_value);
        case item_kind::null:
            return sink.put(markers::null);
        case item_kind::floating:
            return sink.put(head.width == 4 ? markers::float32 : markers::float64) &&
                   binary::store_big(sink, head.width, head.argument);
        case item_kind::unsigned_integer:
        case item_kind::negative_integer:
            return integer(sink, head);
        case item_kind::text_string:
            if (head.subtype == markers::character) {
                return sink.put(markers::character);
            }
            return sink.put(head.subtype == binary::no_subtype ? markers::string : head.subtype) &&
                   encode_length(sink, head.argument);
        case item_kind::byte_string:
            return sink.put(markers::array_begin) && sink.put(markers::type) &&
                   sink.put(head.subtype == binary::no_subtype ? markers::uint8 : head.subtype) &&
                   sink.put(markers::count) && encode_length(sink, head.argument);
        case item_kind::array:
        case item_kind::map:
            return sink.put(head.kind == item_kind::array ? markers::array_begin
                                                          : markers::object_begin) &&
                   (head.indefinite ||
                    (sink.put(markers::count) && encode_length(sink, head.argument)));
        case item_kind::break_stop:
            return sink.put(head.argument == binary::map_end ? markers::object_end
                                                             : markers::array_end);
        default:
            return false;
        }
    }

    template <class Sink>
    static bool encode_length(Sink& sink, std::uint64_t length) {
        return integer(sink, shortest(binary::item_kind::unsigned_integer, length));
    }

private:
    template <class Source>
    static binary::decode_status decode_integer(Source& source, std::uint8_t marker,
                                                binary::item_head& head) {
        head = {};
        auto const info = value_marker_of(marker);
        head.width = info.width;
        head.signed_format = info.signed_format;
        if (!binary::load_big(source, head.width, head.argument)) {
            return binary::decode_status::unexpected_end;
        }
        auto const bits = 8 * head.width;
        auto const sign = std::uint64_t{1} << (bits - 1);
        if (head.signed_format && (head.argument & sign) != 0) {
            auto const mask = bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
            head.kind = binary::item_kind::negative_integer;
            head.argument = ~head.argument & mask;
        }
        return binary::decode_status::ok;
    }

    // `i`, `U`, `I`, `l`, `L` in this order; a negative value has `magnitude` = -1 - value.
    static constexpr std::uint8_t shortest_width(binary::item_kind kind,
                                                 std::uint64_t magnitude) noexcept {
        bool const negative = kind == binary::item_kind::negative_integer;
        if (magnitude <= (negative ? 0x80u - 1 : 0xFFu)) {
            return 1;
        }
        if (magnitude <= 0x7FFFu) {
            return 2;
        }
        return magnitude <= 0x7FFF'FFFFu ? 4 : 8;
    }

    template <class Sink>
    static bool integer(Sink& sink, binary::item_head const& head) {
        auto const marker = integer_marker(head.width, head.signed_format);
        auto const bits =
            head.kind == binary::item_kind::negative_integer ? ~head.argument : head.argument;
        return sink.put(marker) && binary::store_big(sink, head.width, bits);
    }
};

static_assert(binary::head_codec<codec>);

} // namespace bq::format::ubjson::detail
