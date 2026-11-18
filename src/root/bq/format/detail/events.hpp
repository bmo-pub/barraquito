#pragma once

#include <bq/detail/flexarray_codec.hpp>

#include <concepts>
#include <cstddef>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

namespace bq::detail::object_format {

enum class token_kind { string, number, true_value, false_value, null };

enum class node_kind { scalar, sequence, mapping };

template <class K>
inline constexpr bool is_char_string = false;

template <class Traits, class Allocator>
inline constexpr bool is_char_string<std::basic_string<char, Traits, Allocator>> = true;

template <class Tree>
concept document = flexarray_codec::byte_tree<Tree> &&
                   is_char_string<typename std::remove_cvref_t<Tree>::children_type::key_type>;

template <class Payload>
std::string_view payload_text(Payload const& payload) noexcept {
    return {reinterpret_cast<char const*>(payload.data()), payload.size()};
}

template <class Sink>
concept structure_sink =
    requires(Sink& sink, std::string_view text, std::span<std::byte const> bytes) {
        { sink.begin_mapping() } -> std::same_as<bool>;
        { sink.end_mapping() } -> std::same_as<bool>;
        { sink.member_name(text) } -> std::same_as<bool>;
        { sink.begin_sequence() } -> std::same_as<bool>;
        { sink.end_sequence() } -> std::same_as<bool>;
        { sink.scalar(token_kind::string, text) } -> std::same_as<bool>;
        { sink.bytes(bytes) } -> std::same_as<bool>;
    };

template <class Sink>
concept walker_sink =
    structure_sink<Sink> && requires(Sink& sink, std::span<std::byte const> bytes) {
        { sink.binary_name(bytes) } -> std::same_as<bool>;
    };

} // namespace bq::detail::object_format
