#pragma once

#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/detail/binary/source.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <ranges>

namespace bq::detail::format::binary {

enum class item_kind {
    unsigned_integer,
    negative_integer,
    byte_string,
    text_string,
    array,
    map,
    tag,
    ext,
    simple,
    boolean,
    null,
    undefined,
    floating,
    break_stop
};

struct item_head {
    item_kind kind = item_kind::unsigned_integer;
    std::uint64_t argument = 0;
    std::uint8_t width = 0;
    bool indefinite = false;
    std::int8_t ext_type = 0;
    bool signed_format = false;
};

enum class decode_status { ok, syntax, unexpected_end };

constexpr bool is_container(item_kind kind) noexcept {
    return kind == item_kind::array || kind == item_kind::map;
}

constexpr bool is_string(item_kind kind) noexcept {
    return kind == item_kind::byte_string || kind == item_kind::text_string;
}

constexpr bool has_data(item_kind kind) noexcept {
    return is_string(kind) || kind == item_kind::ext;
}

// ADR 0020.
template <class P>
concept head_codec =
    requires(contiguous_source& source, item_head& head, generic_sink<std::byte*, std::byte*>& sink,
             item_head const& written) {
        { P::has_tags } -> std::convertible_to<bool>;
        { P::has_indefinite } -> std::convertible_to<bool>;
        { P::has_undefined_and_simple } -> std::convertible_to<bool>;
        { P::max_size } -> std::convertible_to<std::uint64_t>;
        requires std::same_as<std::ranges::range_value_t<decltype(P::float_widths)>, std::uint8_t>;
        { P::decode(source, head) } -> std::same_as<decode_status>;
        { P::shortest(item_kind::array, std::uint64_t{}) } -> std::same_as<item_head>;
        { P::encode(sink, written) } -> std::same_as<bool>;
    };

} // namespace bq::detail::format::binary
