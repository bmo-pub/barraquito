#pragma once

#include <concepts>
#include <cstddef>
#include <ranges>

namespace bq::detail {

template <class T>
concept byte_element = std::same_as<T, std::byte> || std::same_as<T, char> ||
                       std::same_as<T, unsigned char> || std::same_as<T, signed char>;

template <class R>
concept byte_element_range =
    std::ranges::input_range<R> && byte_element<std::ranges::range_value_t<R>>;

} // namespace bq::detail
