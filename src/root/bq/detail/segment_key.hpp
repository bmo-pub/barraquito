#pragma once

#include <algorithm>
#include <concepts>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail {

template <class T>
concept character = std::same_as<std::remove_cv_t<T>, char> ||
                    std::same_as<std::remove_cv_t<T>, wchar_t> ||
                    std::same_as<std::remove_cv_t<T>, char8_t> ||
                    std::same_as<std::remove_cv_t<T>, char16_t> ||
                    std::same_as<std::remove_cv_t<T>, char32_t>;

template <class T>
concept character_array = std::is_bounded_array_v<std::remove_reference_t<T>> &&
                          character<std::remove_extent_t<std::remove_reference_t<T>>>;

template <class T>
concept character_pointer = std::is_pointer_v<std::remove_cvref_t<T>> &&
                            character<std::remove_pointer_t<std::remove_cvref_t<T>>>;

template <class T>
struct segment_key {
    using type = std::decay_t<T>;
};

template <character_array T>
struct segment_key<T> {
    using type = std::basic_string_view<std::remove_cv_t<std::remove_extent_t<std::remove_reference_t<T>>>>;
};

template <character_pointer T>
struct segment_key<T> {
    using type = std::basic_string_view<std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>>;
};

template <class T>
using segment_key_t = segment_key<T>::type;

template <class T>
constexpr segment_key_t<T> make_segment_key(T&& key) {
    if constexpr (character_array<T>) {
        using char_type = segment_key_t<T>::value_type;
        return segment_key_t<T>(std::ranges::begin(key), std::ranges::find(key, char_type{}));
    } else if constexpr (character_pointer<T>) {
        return segment_key_t<T>(key);
    } else {
        return std::forward<T>(key);
    }
}

template <class T>
inline constexpr bool is_text_key = false;

template <class CharT, class Traits>
inline constexpr bool is_text_key<std::basic_string_view<CharT, Traits>> = true;

template <class CharT, class Traits, class Allocator>
inline constexpr bool is_text_key<std::basic_string<CharT, Traits, Allocator>> = true;

} // namespace detail

} // namespace bq
