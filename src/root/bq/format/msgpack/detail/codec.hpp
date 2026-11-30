#pragma once

#include <bq/format/detail/binary/endian.hpp>
#include <bq/format/detail/binary/item_head.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

namespace bq::format::msgpack::detail {

namespace binary = bq::format::detail::binary;

enum class lead_form : std::uint8_t { fixed, sized, signed_integer, fixext, ext, invalid };

struct lead_entry {
    binary::item_kind kind = binary::item_kind::null;
    lead_form form = lead_form::invalid;
    std::uint8_t argument = 0;
    std::uint8_t width = 0;
};

constexpr std::array<lead_entry, 256> make_leads() noexcept {
    using binary::item_kind;
    std::array<lead_entry, 256> table{};
    auto const run = [&](unsigned first, unsigned last, item_kind kind) {
        for (auto lead = first; lead <= last; ++lead) {
            table[lead] = {kind, lead_form::fixed, static_cast<std::uint8_t>(lead - first), 0};
        }
    };
    auto const widths = [&](unsigned first, item_kind kind, lead_form form,
                            std::array<std::uint8_t, 4> const& sizes, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            table[first + i] = {kind, form, 0, sizes[i]};
        }
    };
    run(0x00, 0x7F, item_kind::unsigned_integer);
    run(0x80, 0x8F, item_kind::map);
    run(0x90, 0x9F, item_kind::array);
    run(0xA0, 0xBF, item_kind::text_string);
    for (unsigned lead = 0xE0; lead <= 0xFF; ++lead) {
        table[lead] = {item_kind::negative_integer, lead_form::fixed,
                       static_cast<std::uint8_t>(0xFF - lead), 0};
    }
    table[0xC0] = {item_kind::null, lead_form::fixed, 0, 0};
    table[0xC2] = {item_kind::boolean, lead_form::fixed, 0, 0};
    table[0xC3] = {item_kind::boolean, lead_form::fixed, 1, 0};
    widths(0xC4, item_kind::byte_string, lead_form::sized, {1, 2, 4}, 3);
    widths(0xC7, item_kind::ext, lead_form::ext, {1, 2, 4}, 3);
    widths(0xCA, item_kind::floating, lead_form::sized, {4, 8}, 2);
    widths(0xCC, item_kind::unsigned_integer, lead_form::sized, {1, 2, 4, 8}, 4);
    widths(0xD0, item_kind::unsigned_integer, lead_form::signed_integer, {1, 2, 4, 8}, 4);
    for (std::uint8_t size = 1, lead = 0xD4; lead <= 0xD8; size *= 2, ++lead) {
        table[lead] = {item_kind::ext, lead_form::fixext, size, 0};
    }
    widths(0xD9, item_kind::text_string, lead_form::sized, {1, 2, 4}, 3);
    widths(0xDC, item_kind::array, lead_form::sized, {2, 4}, 2);
    widths(0xDE, item_kind::map, lead_form::sized, {2, 4}, 2);
    return table;
}

inline constexpr std::array<lead_entry, 256> leads = make_leads();

struct codec {
    static constexpr bool has_tags = false;
    static constexpr bool has_indefinite = false;
    static constexpr bool has_undefined_and_simple = false;
    static constexpr std::uint64_t max_size = 0xFFFF'FFFF;
    static constexpr std::array<std::uint8_t, 2> float_widths = {4, 8};

    template <class Source>
    static binary::decode_status decode(Source& source, binary::item_head& head) {
        using binary::decode_status;
        using binary::item_kind;
        std::uint8_t lead;
        if (!source.take(lead)) {
            return decode_status::unexpected_end;
        }
        auto const entry = leads[lead];
        head = {};
        head.kind = entry.kind;
        switch (entry.form) {
        case lead_form::fixed:
            head.argument = entry.argument;
            return decode_status::ok;
        case lead_form::sized:
            head.width = entry.width;
            return loaded(binary::load_big(source, head.width, head.argument));
        case lead_form::signed_integer:
            head.width = entry.width;
            if (!binary::load_big(source, head.width, head.argument)) {
                return decode_status::unexpected_end;
            }
            sign_extend(head);
            return decode_status::ok;
        case lead_form::fixext:
            head.argument = entry.argument;
            return loaded(ext_type(source, head));
        case lead_form::ext:
            head.width = entry.width;
            return loaded(binary::load_big(source, head.width, head.argument) &&
                          ext_type(source, head));
        case lead_form::invalid:
            break;
        }
        return decode_status::syntax;
    }

    static binary::item_head shortest(binary::item_kind kind, std::uint64_t argument) noexcept {
        return {kind, argument, shortest_width(kind, argument)};
    }

    template <class Sink>
    static bool encode(Sink& sink, binary::item_head const& head) {
        using binary::item_kind;
        auto const width = head.width;
        switch (head.kind) {
        case item_kind::null:
            return sink.put(0xC0);
        case item_kind::boolean:
            return sink.put(head.argument != 0 ? std::uint8_t{0xC3} : std::uint8_t{0xC2});
        case item_kind::floating:
            return sink.put(width == 4 ? std::uint8_t{0xCA} : std::uint8_t{0xCB}) &&
                   binary::store_big(sink, width == 4 ? 4 : 8, head.argument);
        case item_kind::unsigned_integer:
            if (width == 0) {
                return sink.put(static_cast<std::uint8_t>(head.argument));
            }
            return sized(sink, (head.signed_format ? 0xD0 : 0xCC) + width_offset(width), width,
                         head.argument);
        case item_kind::negative_integer:
            return width == 0 ? sink.put(static_cast<std::uint8_t>(~head.argument))
                              : sized(sink, 0xD0 + width_offset(width), width, ~head.argument);
        case item_kind::text_string:
            return width == 0 ? fixed(sink, 0xA0, head.argument)
                              : sized(sink, 0xD9 + width_offset(width), width, head.argument);
        case item_kind::byte_string:
            return sized(sink, 0xC4 + width_offset(width), width, head.argument);
        case item_kind::array:
            return width == 0 ? fixed(sink, 0x90, head.argument)
                              : sized(sink, width == 2 ? 0xDC : 0xDD, width, head.argument);
        case item_kind::map:
            return width == 0 ? fixed(sink, 0x80, head.argument)
                              : sized(sink, width == 2 ? 0xDE : 0xDF, width, head.argument);
        case item_kind::ext:
            return (width == 0 ? fixed(sink, 0xD4, width_offset(head.argument))
                               : sized(sink, 0xC7 + width_offset(width), width, head.argument)) &&
                   sink.put(static_cast<std::uint8_t>(head.ext_type));
        default:
            return false;
        }
    }

private:
    static binary::decode_status loaded(bool complete) noexcept {
        return complete ? binary::decode_status::ok : binary::decode_status::unexpected_end;
    }

    template <class Source>
    static bool ext_type(Source& source, binary::item_head& head) {
        std::uint8_t type;
        if (!source.take(type)) {
            return false;
        }
        head.ext_type = static_cast<std::int8_t>(type);
        return true;
    }

    static void sign_extend(binary::item_head& head) noexcept {
        auto const bits = 8 * head.width;
        auto const sign = std::uint64_t{1} << (bits - 1);
        head.signed_format = true;
        if ((head.argument & sign) != 0) {
            head.kind = binary::item_kind::negative_integer;
            auto const mask = bits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
            head.argument = ~head.argument & mask;
        }
    }

    static constexpr std::uint8_t shortest_width(binary::item_kind kind,
                                                 std::uint64_t argument) noexcept {
        using binary::item_kind;
        switch (kind) {
        case item_kind::unsigned_integer:
            return argument < 0x80 ? 0 : sized_width(argument);
        case item_kind::negative_integer:
            return argument < 0x20 ? 0 : signed_width(argument);
        case item_kind::text_string:
            return argument < 0x20 ? 0 : string_width(argument);
        case item_kind::byte_string:
            return string_width(argument);
        case item_kind::array:
        case item_kind::map:
            return argument < 0x10 ? 0 : argument <= 0xFFFF ? 2 : 4;
        case item_kind::ext:
            return is_fixext_size(argument) ? 0 : string_width(argument);
        default:
            return 0;
        }
    }

    static constexpr std::uint8_t sized_width(std::uint64_t argument) noexcept {
        if (argument <= 0xFF) {
            return 1;
        }
        if (argument <= 0xFFFF) {
            return 2;
        }
        return argument <= 0xFFFF'FFFF ? 4 : 8;
    }

    static constexpr std::uint8_t signed_width(std::uint64_t argument) noexcept {
        if (argument <= 0x7F) {
            return 1;
        }
        if (argument <= 0x7FFF) {
            return 2;
        }
        return argument <= 0x7FFF'FFFF ? 4 : 8;
    }

    static constexpr std::uint8_t string_width(std::uint64_t argument) noexcept {
        return argument <= 0xFF ? 1 : argument <= 0xFFFF ? 2 : 4;
    }

    static constexpr bool is_fixext_size(std::uint64_t size) noexcept {
        return size == 1 || size == 2 || size == 4 || size == 8 || size == 16;
    }

    static constexpr unsigned width_offset(std::uint64_t size) noexcept {
        return size == 1 ? 0 : size == 2 ? 1 : size == 4 ? 2 : size == 8 ? 3 : 4;
    }

    template <class Sink>
    static bool fixed(Sink& sink, unsigned first, std::uint64_t argument) {
        return sink.put(static_cast<std::uint8_t>(first + argument));
    }

    template <class Sink>
    static bool sized(Sink& sink, unsigned lead, std::uint8_t width, std::uint64_t argument) {
        return sink.put(static_cast<std::uint8_t>(lead)) &&
               binary::store_big(sink, width, argument);
    }
};

static_assert(binary::head_codec<codec>);

} // namespace bq::format::msgpack::detail
