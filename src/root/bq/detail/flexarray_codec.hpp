#pragma once

#include <bq/codec.hpp>
#include <bq/flexarray.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <span>
#include <type_traits>
#include <utility>

namespace bq::detail::flexarray_codec {

template <class P>
inline constexpr bool is_byte_owner = false;

template <class Tag, class Allocator>
inline constexpr bool is_byte_owner<bq::flexarray<std::byte, Tag, Allocator>> = true;

template <class P>
concept byte_owner = is_byte_owner<std::remove_cvref_t<P>>;

template <class P>
inline constexpr bool is_const_byte_view = false;

template <class Tag>
inline constexpr bool is_const_byte_view<bq::flexarray_view<std::byte const, Tag>> = true;

template <class P>
concept byte_payload = byte_owner<P> || is_const_byte_view<std::remove_cvref_t<P>>;

template <class Tree>
concept byte_tree = requires { typename std::remove_cvref_t<Tree>::payload_type; } &&
                    byte_owner<typename std::remove_cvref_t<Tree>::payload_type>;

template <class Tree>
concept byte_source_tree = requires { typename std::remove_cvref_t<Tree>::payload_type; } &&
                           byte_payload<typename std::remove_cvref_t<Tree>::payload_type>;

template <class P, class T>
concept borrowable_as =
    byte_payload<P> && std::is_lvalue_reference_v<P> &&
    flexarray::element<std::remove_const_t<T>> &&
    (std::is_const_v<T> || (byte_owner<P> && !std::is_const_v<std::remove_reference_t<P>>));

template <class Tree, class T>
concept borrowable_tree_as =
    byte_source_tree<Tree> && borrowable_as<decltype(std::declval<Tree>().payload()), T>;

inline conversion_failure failure_of(flexarray_cast_failure failure) noexcept {
    return {failure.reason == flexarray_cast_errc::insufficient_alignment
                ? conversion_reason::insufficient_alignment
                : conversion_reason::incompatible_size};
}

template <class Target, class Source>
auto cast(Source&& source) {
    return flexarray::checked_cast<Target>(std::forward<Source>(source))
        .transform_error(failure_of);
}

inline constexpr auto size_failure =
    std::unexpected(conversion_failure{conversion_reason::incompatible_size});

template <class T, std::size_t Extent = std::dynamic_extent, class P>
auto borrow(P& payload) -> std::expected<std::span<T, Extent>, conversion_failure> {
    if constexpr (Extent != std::dynamic_extent) {
        if (payload.size() % sizeof(T) != 0 || payload.size() / sizeof(T) != Extent) {
            return size_failure;
        }
    }
    return cast<flexarray_view<T>>(payload).transform(
        [](flexarray_view<T> view) { return std::span<T, Extent>(view.data(), view.size()); });
}

template <class V>
inline constexpr bool is_borrowed_handle = false;

template <class T, std::size_t Extent>
inline constexpr bool is_borrowed_handle<std::span<T, Extent>> =
    flexarray::element<std::remove_const_t<T>>;

template <class T, class Tag>
inline constexpr bool is_borrowed_handle<flexarray_view<T, Tag>> = true;

template <class T, class Tag, class Allocator>
inline constexpr bool is_borrowed_handle<flexarray_ref<T, Tag, Allocator>> = true;

template <class V>
concept borrowed_handle = is_borrowed_handle<std::remove_cvref_t<V>>;

} // namespace bq::detail::flexarray_codec
