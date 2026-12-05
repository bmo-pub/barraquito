#pragma once

#include <bq/detail/flexarray_codec.hpp>

#include <string>
#include <string_view>
#include <type_traits>

namespace bq::format::detail {

template <class K>
inline constexpr bool is_char_string = false;

template <class Traits, class Allocator>
inline constexpr bool is_char_string<std::basic_string<char, Traits, Allocator>> = true;

template <class K>
inline constexpr bool is_char_text = is_char_string<K>;

template <class Traits>
inline constexpr bool is_char_text<std::basic_string_view<char, Traits>> = true;

template <class Tree>
concept source_document = bq::detail::flexarray_codec::byte_source_tree<Tree> &&
                          is_char_text<typename std::remove_cvref_t<Tree>::children_type::key_type>;

template <class Tree>
concept document = source_document<Tree> && bq::detail::flexarray_codec::byte_tree<Tree> &&
                   is_char_string<typename std::remove_cvref_t<Tree>::children_type::key_type>;

template <class Payload>
std::string_view payload_text(Payload const& payload) noexcept {
    return {reinterpret_cast<char const*>(payload.data()), payload.size()};
}

} // namespace bq::format::detail
