#pragma once

#include <bq/detail/binary.hpp>
#include <bq/doc.hpp>
#include <bq/format/bson/detail/interop_builder.hpp>
#include <bq/format/bson/detail/native_builder.hpp>
#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/detail/binary/source.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>

namespace bq::bson {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

} // namespace bq::bson

namespace bq::detail::bson {

template <class Tree, class Builder, class Source>
auto parse_source(Source& source, Builder& builder, std::size_t max_depth)
    -> std::expected<Tree, bq::bson::read_error> {
    parser<Source, Builder> elements(source, builder, max_depth);
    if (!elements.parse()) {
        return std::unexpected(
            bq::bson::read_error{{elements.failure().errc, elements.failure().offset}});
    }
    return std::move(builder).result();
}

// ADR 0019: bounded arrays are read whole.
template <class Tree, class Builder, byte_element_range I>
auto parse_input(I&& input, Builder& builder, std::size_t max_depth)
    -> std::expected<Tree, bq::bson::read_error> {
    if constexpr (std::ranges::contiguous_range<I> && std::ranges::sized_range<I>) {
        format::binary::contiguous_source source(std::ranges::data(input), std::ranges::size(input));
        return parse_source<Tree>(source, builder, max_depth);
    } else {
        format::binary::iterator_source source(std::ranges::begin(input), std::ranges::end(input));
        return parse_source<Tree>(source, builder, max_depth);
    }
}

template <class Profile, class Tree, class I>
auto read(I&& input, bq::bson::read_options const& options, Tree root)
    -> std::expected<Tree, bq::bson::read_error> {
    if constexpr (std::same_as<Profile, bq::format::native_t>) {
        native_builder<Tree> builder(std::move(root), options.max_entries);
        return parse_input<Tree>(std::forward<I>(input), builder, options.max_depth);
    } else {
        interop_builder<Tree> builder(std::move(root), options.max_entries);
        return parse_input<Tree>(std::forward<I>(input), builder, options.max_depth);
    }
}

} // namespace bq::detail::bson

namespace bq::bson {

template <class Tree = bq::doc, bq::detail::byte_element_range I>
    requires bq::detail::format::document<Tree>
auto read(I&& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::native_t>(std::forward<I>(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::native_t>(std::forward<I>(input), options,
                                                          Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::native_t>(std::forward<I>(input), {},
                                                          Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::byte_element_range I>
    requires bq::detail::format::document<Tree>
auto read(I&& input, bq::format::native_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), options);
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::native_t, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), options, allocator);
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::native_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), allocator);
}

template <class Tree = bq::doc, bq::detail::byte_element_range I>
    requires bq::detail::format::document<Tree>
auto read(I&& input, bq::format::interop_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::interop_t>(std::forward<I>(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::interop_t>(std::forward<I>(input), options,
                                                           Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::bson::read<bq::format::interop_t>(std::forward<I>(input), {},
                                                           Tree(allocator));
}

} // namespace bq::bson
