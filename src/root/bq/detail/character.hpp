#pragma once

#include <concepts>
#include <type_traits>

namespace bq::detail {

template <class T>
concept character = std::same_as<T, char> || std::same_as<T, wchar_t> || std::same_as<T, char8_t> ||
                    std::same_as<T, char16_t> || std::same_as<T, char32_t>;

template <class T>
concept character_array = std::is_bounded_array_v<std::remove_cvref_t<T>> &&
                          character<std::remove_extent_t<std::remove_cvref_t<T>>>;

template <class T>
concept character_pointer =
    std::is_pointer_v<std::remove_cvref_t<T>> &&
    character<std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>>;

} // namespace bq::detail
