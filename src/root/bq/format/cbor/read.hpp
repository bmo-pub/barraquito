#pragma once

#include <bq/detail/binary.hpp>
#include <bq/doc.hpp>
#include <bq/format/cbor/detail/codec.hpp>
#include <bq/format/cbor/detail/names.hpp>
#include <bq/format/cbor/error.hpp>
#include <bq/format/detail/binary/interop_reader.hpp>
#include <bq/format/detail/binary/native_reader.hpp>
#include <bq/format/detail/binary/read.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <type_traits>
#include <utility>

namespace bq::cbor {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

} // namespace bq::cbor

namespace bq::detail::cbor {

template <class Profile, class Tree, class I>
auto read(I&& input, bq::cbor::read_options const& options, Tree root)
    -> std::expected<Tree, bq::cbor::read_error> {
    using reader_type = std::conditional_t<std::same_as<Profile, bq::format::native_t>,
                                           format::binary::native_reader<Tree>,
                                           format::binary::interop_reader<Tree, interop_names>>;
    reader_type reader(std::move(root), options.max_entries);
    auto result =
        format::binary::read_input<Tree, codec>(std::forward<I>(input), reader, options.max_depth);
    if (!result) {
        return std::unexpected(bq::cbor::read_error{
            {format::binary::read_errc_of<bq::cbor::read_errc>(result.error().errc),
             result.error().offset}});
    }
    return std::move(*result);
}

} // namespace bq::detail::cbor

namespace bq::cbor {

template <class Tree = bq::doc, bq::detail::byte_element_range I>
    requires bq::detail::format::document<Tree>
auto read(I&& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::cbor::read<bq::format::native_t>(std::forward<I>(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::cbor::read<bq::format::native_t>(std::forward<I>(input), options,
                                                        Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::cbor::read<bq::format::native_t>(std::forward<I>(input), {},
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
    return bq::detail::cbor::read<bq::format::interop_t>(std::forward<I>(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::cbor::read<bq::format::interop_t>(std::forward<I>(input), options,
                                                         Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::byte_element_range I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::cbor::read<bq::format::interop_t>(std::forward<I>(input), {},
                                                         Tree(allocator));
}

} // namespace bq::cbor
