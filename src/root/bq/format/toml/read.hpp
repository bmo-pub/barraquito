#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/array_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml/detail/interop_policy.hpp>
#include <bq/format/toml/detail/native_policy.hpp>
#include <bq/format/toml/detail/parser.hpp>
#include <bq/format/toml/error.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <string_view>
#include <type_traits>

namespace bq::toml {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

} // namespace bq::toml

namespace bq::detail::toml {

inline bool starts_with_wide_bom(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\x00\x00\xFE\xFF"sv);
}

inline bq::toml::read_error error_at(std::string_view input, failure const& failed) noexcept {
    auto const offset = std::min(failed.offset, input.size());
    std::string_view const before = input.substr(0, offset);
    auto const last_line_feed = before.rfind('\n');
    return {{failed.errc, offset},
            1 + static_cast<std::size_t>(std::ranges::count(before, '\n')),
            last_line_feed == std::string_view::npos ? offset + 1 : offset - last_line_feed};
}

template <class Profile, class Tree>
auto read(std::string_view input, bq::toml::read_options const& options, Tree root)
    -> std::expected<Tree, bq::toml::read_error> {
    if (starts_with_wide_bom(input)) {
        return std::unexpected(error_at(input, {bq::toml::read_errc::invalid_text, 0}));
    }
    if (auto const invalid = format::first_invalid_utf8(input)) {
        return std::unexpected(error_at(input, {bq::toml::read_errc::invalid_text, *invalid}));
    }
    std::size_t const skipped =
        input.starts_with(format::utf8_byte_order_mark) ? format::utf8_byte_order_mark.size() : 0;
    using policy_type = std::conditional_t<std::same_as<Profile, bq::format::native_t>,
                                           native_policy<Tree>, interop_policy<Tree>>;
    policy_type policy;
    parser<policy_type, Tree> document_parser(input, skipped, options.max_depth,
                                              options.max_entries, root, policy);
    if (!document_parser.parse()) {
        return std::unexpected(error_at(input, document_parser.first_failure()));
    }
    policy.finish(document_parser.states());
    return root;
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

} // namespace bq::detail::toml

namespace bq::toml {

template <class Tree = bq::doc, bq::detail::toml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::native_t>(bq::detail::toml::text_of(input), options,
                                                        Tree());
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::native_t>(bq::detail::toml::text_of(input), options,
                                                        Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::native_t>(bq::detail::toml::text_of(input), {},
                                                        Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::toml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, bq::format::native_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return read<Tree>(input, options);
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return read<Tree>(input, options, allocator);
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(input, allocator);
}

template <class Tree = bq::doc, bq::detail::toml::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, bq::format::interop_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::interop_t>(bq::detail::toml::text_of(input), options,
                                                         Tree());
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::interop_t>(bq::detail::toml::text_of(input), options,
                                                         Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::toml::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::toml::read<bq::format::interop_t>(bq::detail::toml::text_of(input), {},
                                                         Tree(allocator));
}

} // namespace bq::toml
