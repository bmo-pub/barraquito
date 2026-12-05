#pragma once

#include <bq/detail/flexarray_codec.hpp>

#include <cstring>
#include <memory>

namespace bq {

template <class T>
struct bin {
    T value;
};

template <class T>
bin(T) -> bin<T>;

template <detail::flexarray_codec::byte_source_tree Tree, detail::flexarray::element T>
auto decode_tree(Tree&& source, type_tag<bin<T>>) -> std::expected<T, conversion_failure> {
    auto&& payload = std::forward<Tree>(source).payload();
    if (payload.size() != sizeof(T)) {
        return detail::flexarray_codec::size_failure;
    }
    alignas(T) std::byte buffer[sizeof(T)];
    std::memcpy(buffer, payload.data(), sizeof(T));
    return *detail::flexarray::start_lifetimes<T>(buffer, 1);
}

template <class Tree, class T>
    requires detail::flexarray_codec::borrowable_tree_as<Tree&&, T>
auto decode_tree(Tree&& source, type_tag<bin<T&>>)
    -> std::expected<std::reference_wrapper<T>, conversion_failure> {
    return detail::flexarray_codec::borrow<T, 1>(source.payload())
        .transform([](std::span<T, 1> borrowed) { return std::ref(borrowed.front()); });
}

template <class Tree, class T>
    requires detail::flexarray_codec::borrowable_tree_as<Tree&&, T>
auto decode_tree(Tree&& source, type_tag<T&>)
    -> std::expected<std::reference_wrapper<T>, conversion_failure> {
    return decode_tree(source, type_tag<bin<T&>>{});
}

template <class Tree, class T, std::size_t Extent>
    requires detail::flexarray_codec::borrowable_tree_as<Tree&&, T>
auto decode_tree(Tree&& source, type_tag<std::span<T, Extent>>)
    -> std::expected<std::span<T, Extent>, conversion_failure> {
    return detail::flexarray_codec::borrow<T, Extent>(source.payload());
}

template <class Tree, class T, class Tag>
    requires detail::flexarray_codec::borrowable_tree_as<Tree&&, T>
auto decode_tree(Tree&& source, type_tag<flexarray_view<T, Tag>>)
    -> std::expected<flexarray_view<T, Tag>, conversion_failure> {
    return detail::flexarray_codec::cast<flexarray_view<T, Tag>>(source.payload());
}

template <class Tree, class T, class Tag, class Allocator>
    requires detail::flexarray_codec::borrowable_tree_as<Tree&&, T> && requires(Tree& source) {
        detail::flexarray::checked_cast<flexarray_ref<T, Tag, Allocator>>(source.payload());
    }
auto decode_tree(Tree&& source, type_tag<flexarray_ref<T, Tag, Allocator>>)
    -> std::expected<flexarray_ref<T, Tag, Allocator>, conversion_failure> {
    return detail::flexarray_codec::cast<flexarray_ref<T, Tag, Allocator>>(source.payload());
}

template <detail::flexarray_codec::byte_source_tree Tree, class T, class Tag, class Allocator>
auto decode_tree(Tree&& source, type_tag<bq::flexarray<T, Tag, Allocator>>)
    -> std::expected<bq::flexarray<T, Tag, Allocator>, conversion_failure> {
    return detail::flexarray_codec::cast<bq::flexarray<T, Tag, Allocator>>(
        std::forward<Tree>(source).payload());
}

template <detail::flexarray_codec::byte_tree Tree, detail::flexarray::element T>
auto encode_tree(Tree& target, bin<T> const& value) -> std::expected<void, conversion_failure> {
    target.payload().assign_range(std::as_bytes(std::span(std::addressof(value.value), 1)));
    return {};
}

template <detail::flexarray_codec::byte_tree Tree, detail::flexarray_codec::borrowed_handle V>
auto encode_tree(Tree& target, V&& value) -> std::expected<void, conversion_failure> {
    target.payload().assign_range(std::as_bytes(std::span(value.data(), value.size())));
    return {};
}

template <detail::flexarray_codec::byte_tree Tree, class T, class Tag, class Allocator>
auto encode_tree(Tree& target, bq::flexarray<T, Tag, Allocator> const& value)
    -> std::expected<void, conversion_failure> {
    target.payload().assign_storage(value);
    return {};
}

template <detail::flexarray_codec::byte_tree Tree, class T, class Tag, class Allocator>
auto encode_tree(Tree& target, bq::flexarray<T, Tag, Allocator>&& value)
    -> std::expected<void, conversion_failure> {
    target.payload().assign_storage(std::move(value));
    return {};
}

} // namespace bq
