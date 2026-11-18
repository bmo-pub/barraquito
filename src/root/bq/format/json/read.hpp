#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/builder.hpp>
#include <bq/format/detail/interop_builder.hpp>
#include <bq/format/json/detail/parser.hpp>
#include <bq/format/profile.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <expected>
#include <iterator>
#include <memory>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::json {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

enum class read_errc { syntax, unexpected_end, depth_limit, entry_limit };

struct read_error {
    read_errc errc;
    std::size_t offset;
    std::size_t line;
    std::size_t column;

    friend constexpr bool operator==(read_error const&, read_error const&) noexcept = default;
};

} // namespace bq::json

namespace bq::detail::json {

inline bq::json::read_errc read_errc_of(parse_errc errc) noexcept {
    using bq::json::read_errc;
    switch (errc) {
    case parse_errc::syntax:
        return read_errc::syntax;
    case parse_errc::unexpected_end:
        return read_errc::unexpected_end;
    case parse_errc::depth_limit:
        return read_errc::depth_limit;
    case parse_errc::builder:
        return read_errc::entry_limit;
    }
    return read_errc::syntax;
}

template <class Tree>
object_format::builder<Tree, object_format::empty_policy> builder_for(bq::format::native_t);

template <class Tree>
object_format::interop_builder<Tree> builder_for(bq::format::interop_t);

template <class Tree, class Profile, class I, class S>
auto read(I it, S end, bq::json::read_options const& options, Tree root)
    -> std::expected<Tree, bq::json::read_error> {
    decltype(builder_for<Tree>(std::declval<Profile>())) builder(std::move(root), options.max_entries);
    parser parser(std::move(it), std::move(end), builder, options.max_depth);
    if (!parser.parse()) {
        auto const& [errc, at] = parser.failure();
        return std::unexpected(
            bq::json::read_error{read_errc_of(errc), at.offset, at.line, at.column});
    }
    return std::move(builder).result();
}

template <class Tree, class Profile, class I>
auto read(I&& input, bq::json::read_options const& options, Tree root)
    -> std::expected<Tree, bq::json::read_error> {
    using range = std::remove_cvref_t<I>;
    if constexpr (std::is_bounded_array_v<range>) {
        char const* const first = std::ranges::data(input);
        char const* const last = std::ranges::find(input, '\0');
        return read<Tree, Profile>(first, last, options, std::move(root));
    } else if constexpr (std::ranges::contiguous_range<I> && std::ranges::sized_range<I>) {
        char const* const first = std::ranges::data(input);
        return read<Tree, Profile>(first, first + std::ranges::size(input), options,
                                   std::move(root));
    } else {
        return read<Tree, Profile>(std::ranges::begin(input), std::ranges::end(input), options,
                                   std::move(root));
    }
}

template <class I>
concept char_input =
    std::ranges::input_range<I> && std::same_as<std::ranges::range_value_t<I>, char>;

} // namespace bq::detail::json

namespace bq::json {

template <class Tree = bq::doc, bq::detail::json::char_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I&& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::native_t>(std::forward<I>(input), options,
                                                              Tree());
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::native_t>(std::forward<I>(input), options,
                                                              Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::native_t>(std::forward<I>(input), {},
                                                              Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::json::char_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I&& input, bq::format::native_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), options);
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::native_t, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), options, allocator);
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::native_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(std::forward<I>(input), allocator);
}

template <class Tree = bq::doc, bq::detail::json::char_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I&& input, bq::format::interop_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::interop_t>(std::forward<I>(input), options,
                                                               Tree());
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::interop_t>(std::forward<I>(input), options,
                                                               Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::json::char_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I&& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::json::read<Tree, bq::format::interop_t>(std::forward<I>(input), {},
                                                               Tree(allocator));
}

} // namespace bq::json
