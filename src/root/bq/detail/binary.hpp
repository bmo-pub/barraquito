#pragma once

#include <concepts>
#include <cstddef>
#include <ranges>
#include <span>

namespace bq::detail {

template <class T>
concept byte_element = std::same_as<T, std::byte> || std::same_as<T, char> ||
                       std::same_as<T, unsigned char> || std::same_as<T, signed char>;

template <class R>
concept byte_element_range =
    std::ranges::input_range<R> && byte_element<std::ranges::range_value_t<R>>;

template <class R>
    requires std::ranges::contiguous_range<R const> && std::ranges::sized_range<R const>
std::span<std::byte const> byte_span(R const& range) noexcept {
    return std::as_bytes(std::span(std::ranges::data(range), std::ranges::size(range)));
}

} // namespace bq::detail
