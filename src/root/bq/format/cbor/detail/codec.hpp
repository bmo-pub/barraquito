#pragma once

#include <bq/format/detail/binary/endian.hpp>
#include <bq/format/detail/binary/item_head.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace bq::format::cbor::detail {

namespace binary = bq::format::detail::binary;

struct codec {
    static constexpr bool has_tags = true;
    static constexpr bool has_indefinite = true;
    static constexpr bool has_undefined_and_simple = true;
    static constexpr std::uint64_t max_size = std::numeric_limits<std::uint64_t>::max();
    static constexpr std::array<std::uint8_t, 3> float_widths = {2, 4, 8};

    template <class Source>
    static binary::decode_status decode(Source& source, binary::item_head& head) {
        using binary::decode_status;
        using binary::item_kind;
        std::uint8_t lead;
        if (!source.take(lead)) {
            return decode_status::unexpected_end;
        }
        auto const major = lead >> 5;
        auto const info = static_cast<std::uint8_t>(lead & 0x1F);
        head = {};
        if (info < 24) {
            head.argument = info;
        } else if (info < 28) {
            head.width = static_cast<std::uint8_t>(1u << (info - 24));
            if (!binary::load_big(source, head.width, head.argument)) {
                return decode_status::unexpected_end;
            }
        } else if (info < 31) {
            return decode_status::syntax;
        }
        bool const indefinite = info == 31;
        switch (major) {
        case 0:
        case 1:
        case 6:
            if (indefinite) {
                return decode_status::syntax;
            }
            head.kind = major == 0   ? item_kind::unsigned_integer
                        : major == 1 ? item_kind::negative_integer
                                     : item_kind::tag;
            return decode_status::ok;
        case 2:
        case 3:
        case 4:
        case 5:
            head.kind = kinds[major - 2];
            head.indefinite = indefinite;
            return decode_status::ok;
        default:
            return simple_or_float(info, head);
        }
    }

    static binary::item_head shortest(binary::item_kind kind, std::uint64_t argument) noexcept {
        return {kind, argument, shortest_width(argument)};
    }

    template <class Sink>
    static bool encode(Sink& sink, binary::item_head const& head) {
        using binary::item_kind;
        switch (head.kind) {
        case item_kind::boolean:
            return sink.put(head.argument != 0 ? std::uint8_t{0xF5} : std::uint8_t{0xF4});
        case item_kind::null:
            return sink.put(0xF6);
        case item_kind::undefined:
            return sink.put(0xF7);
        case item_kind::break_stop:
            return sink.put(0xFF);
        case item_kind::floating:
            return argument_head(sink, 7, head.width, head.argument);
        case item_kind::simple:
            return argument_head(sink, 7, head.argument < 24 ? 0 : 1, head.argument);
        default:
            return argument_head(sink, major_of(head.kind), head.width, head.argument);
        }
    }

private:
    static constexpr binary::item_kind kinds[] = {binary::item_kind::byte_string,
                                                  binary::item_kind::text_string,
                                                  binary::item_kind::array, binary::item_kind::map};

    static binary::decode_status simple_or_float(std::uint8_t info, binary::item_head& head) {
        using binary::decode_status;
        using binary::item_kind;
        switch (info) {
        case 20:
        case 21:
            head.kind = item_kind::boolean;
            head.argument = info == 21;
            return decode_status::ok;
        case 22:
            head.kind = item_kind::null;
            return decode_status::ok;
        case 23:
            head.kind = item_kind::undefined;
            return decode_status::ok;
        case 24:
            head.kind = item_kind::simple;
            return head.argument < 32 ? decode_status::syntax : decode_status::ok;
        case 25:
        case 26:
        case 27:
            head.kind = item_kind::floating;
            return decode_status::ok;
        case 31:
            head.kind = item_kind::break_stop;
            return decode_status::ok;
        default:
            head.kind = item_kind::simple;
            return decode_status::ok;
        }
    }

    static constexpr std::uint8_t shortest_width(std::uint64_t argument) noexcept {
        if (argument < 24) {
            return 0;
        }
        if (argument <= 0xFF) {
            return 1;
        }
        if (argument <= 0xFFFF) {
            return 2;
        }
        return argument <= 0xFFFF'FFFF ? 4 : 8;
    }

    static constexpr std::uint8_t major_of(binary::item_kind kind) noexcept {
        using binary::item_kind;
        switch (kind) {
        case item_kind::negative_integer:
            return 1;
        case item_kind::byte_string:
            return 2;
        case item_kind::text_string:
            return 3;
        case item_kind::array:
            return 4;
        case item_kind::map:
            return 5;
        case item_kind::tag:
            return 6;
        default:
            return 0;
        }
    }

    template <class Sink>
    static bool argument_head(Sink& sink, std::uint8_t major, std::uint8_t width,
                              std::uint64_t argument) {
        auto const lead = [&](unsigned info) {
            return sink.put(static_cast<std::uint8_t>(major << 5 | info));
        };
        switch (width) {
        case 0:
            return lead(static_cast<unsigned>(argument));
        case 1:
            return lead(24) && binary::store_big(sink, 1, argument);
        case 2:
            return lead(25) && binary::store_big(sink, 2, argument);
        case 4:
            return lead(26) && binary::store_big(sink, 4, argument);
        default:
            return lead(27) && binary::store_big(sink, 8, argument);
        }
    }
};

static_assert(binary::head_codec<codec>);

} // namespace bq::format::cbor::detail
