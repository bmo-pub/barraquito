#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/array_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml/detail/expat.hpp>
#include <bq/format/xml/detail/interop_builder.hpp>
#include <bq/format/xml/detail/native_builder.hpp>
#include <bq/format/xml/error.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::xml {

enum class whitespace { keep, drop };

enum class comments { keep, drop };

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
    xml::whitespace whitespace = whitespace::keep;
    xml::comments comments = comments::keep;
};

} // namespace bq::xml

namespace bq::detail::xml {

template <class Profile, class Tree>
struct builder_for {
    using type = native_builder<Tree>;
};

template <class Tree>
struct builder_for<bq::format::interop_t, Tree> {
    using type = interop_builder<Tree>;
};

template <class Profile, class Tree>
auto read(std::string_view input, bq::xml::read_options const& options, Tree root)
    -> std::expected<Tree, bq::xml::read_error> {
    typename builder_for<Profile, Tree>::type builder(std::move(root), options);
    if (auto const failed = parse(input, builder)) {
        return std::unexpected(*failed);
    }
    return std::move(builder).result();
}

template <class I>
concept text_input = std::ranges::contiguous_range<I> && std::ranges::sized_range<I> &&
                     std::same_as<std::ranges::range_value_t<I>, char>;

template <text_input I>
std::string_view text_of(I const& input) noexcept {
    if constexpr (std::is_bounded_array_v<I>) {
        return format::array_text(input);
    } else {
        return {std::ranges::data(input), std::ranges::size(input)};
    }
}

} // namespace bq::detail::xml

namespace bq::xml {

template <class Tree = bq::doc, bq::detail::xml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), options,
                                                       Tree());
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), options,
                                                       Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), {},
                                                       Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::xml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, bq::format::native_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), options,
                                                       Tree());
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), options,
                                                       Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::native_t>(bq::detail::xml::text_of(input), {},
                                                       Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::xml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, bq::format::interop_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::interop_t>(bq::detail::xml::text_of(input), options,
                                                        Tree());
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::interop_t>(bq::detail::xml::text_of(input), options,
                                                        Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::xml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::xml::read<bq::format::interop_t>(bq::detail::xml::text_of(input), {},
                                                        Tree(allocator));
}

} // namespace bq::xml
