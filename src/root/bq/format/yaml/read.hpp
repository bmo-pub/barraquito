#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/builder.hpp>
#include <bq/format/detail/interop_builder.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml/detail/handler.hpp>
#include <bq/format/yaml/detail/native_policy.hpp>

#include <ryml_all.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::yaml {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

enum class read_errc {
    syntax,
    unexpected_end,
    depth_limit,
    entry_limit,
    multiple_documents,
    unsupported_key,
    unsupported_encoding,
    unknown_anchor,
    recursive_alias,
    invalid_merge
};

struct read_error {
    read_errc errc;
    std::size_t offset;
    std::size_t line;
    std::size_t column;

    friend constexpr bool operator==(read_error const&, read_error const&) noexcept = default;
};

} // namespace bq::yaml

namespace bq::detail::yaml {

inline bool starts_with_wide_bom(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\x00\x00\xFE\xFF"sv);
}

inline bq::yaml::read_error error_at(std::string_view input, bq::yaml::read_errc errc,
                                     std::size_t offset) noexcept {
    offset = std::min(offset, input.size());
    std::string_view const before = input.substr(0, offset);
    auto const last_line_feed = before.rfind('\n');
    return {errc, offset, 1 + static_cast<std::size_t>(std::ranges::count(before, '\n')),
            last_line_feed == std::string_view::npos ? offset + 1 : offset - last_line_feed};
}

inline bq::yaml::read_errc read_errc_of(handler_errc errc) noexcept {
    using bq::yaml::read_errc;
    switch (errc) {
    case handler_errc::syntax:
        return read_errc::syntax;
    case handler_errc::depth_limit:
        return read_errc::depth_limit;
    case handler_errc::entry_limit:
        return read_errc::entry_limit;
    case handler_errc::multiple_documents:
        return read_errc::multiple_documents;
    case handler_errc::unsupported_key:
        return read_errc::unsupported_key;
    case handler_errc::unknown_anchor:
        return read_errc::unknown_anchor;
    case handler_errc::recursive_alias:
        return read_errc::recursive_alias;
    case handler_errc::invalid_merge:
        return read_errc::invalid_merge;
    }
    return read_errc::syntax;
}

enum class binary_reading { raw, filtered };

template <class Tree>
object_format::builder<Tree, native_policy<Tree>> builder_for(bq::format::native_t);

template <class Tree>
object_format::interop_builder<Tree> builder_for(bq::format::interop_t);

// rapidyaml v0.16.0 has no setter for the options of a live `ParseEngine`: `options()` returns a
// const reference to the engine's own `m_options` member, which is not const, so writing through
// it is defined. The engine reads `m_options.scalar_filtering()` at each scalar, so a change
// applies to the next scalar of the same parse.
template <class Engine>
c4::yml::ParserOptions& mutable_options(Engine& parser) noexcept {
    return const_cast<c4::yml::ParserOptions&>(parser.options());
}

template <class Profile, class Tree>
auto parse(std::string_view input, std::size_t skipped, bq::yaml::read_options const& options,
           Tree& root, binary_reading binary) -> std::optional<bq::yaml::read_error> {
    using bq::yaml::read_errc;
    using builder_type = decltype(builder_for<Tree>(std::declval<Profile>()));
    std::string buffer(input.substr(skipped));
    auto const like = using_allocator_of(root);
    builder_type builder(std::move(root), options.max_entries);
    handler<builder_type, Profile> events(builder, options.max_depth, like);
    c4::yml::ParseEngine<handler<builder_type, Profile>> parser(&events);
    if (binary == binary_reading::raw) {
        events.read_raw_binary(mutable_options(parser));
    }
    try {
        parser.parse_in_place_ev("", c4::substr(buffer.data(), buffer.size()));
    } catch (handler_failure const& failure) {
        auto const at = failure.offset == unknown_offset ? events.offset() : failure.offset;
        auto errc = read_errc_of(failure.errc);
        if (errc == read_errc::syntax && at >= buffer.size()) {
            errc = read_errc::unexpected_end;
        }
        return error_at(input, errc, skipped + at);
    } catch (raw_binary_failure const&) {
        root = std::move(builder).result();
        root.children().clear();
        root.payload().clear();
        return parse<Profile>(input, skipped, options, root, binary_reading::filtered);
    }
    root = std::move(builder).result();
    return std::nullopt;
}

template <class Profile = bq::format::native_t, class Tree>
auto read(std::string_view input, bq::yaml::read_options const& options, Tree root)
    -> std::expected<Tree, bq::yaml::read_error> {
    using bq::yaml::read_errc;
    if (starts_with_wide_bom(input)) {
        return std::unexpected(error_at(input, read_errc::unsupported_encoding, 0));
    }
    std::size_t const skipped = input.starts_with(object_format::utf8_byte_order_mark)
                                    ? object_format::utf8_byte_order_mark.size()
                                    : 0;
    if (auto const error = parse<Profile>(input, skipped, options, root, binary_reading::raw)) {
        return std::unexpected(*error);
    }
    return root;
}

template <class I>
concept text_input = std::ranges::contiguous_range<I> && std::ranges::sized_range<I> &&
                     std::same_as<std::ranges::range_value_t<I>, char>;

template <text_input I>
std::string_view text_of(I const& input) noexcept {
    char const* const first = std::ranges::data(input);
    if constexpr (std::is_bounded_array_v<I>) {
        return {first, std::ranges::find(input, '\0')};
    } else {
        return {first, std::ranges::size(input)};
    }
}

} // namespace bq::detail::yaml

namespace bq::yaml {

template <class Tree = bq::doc, bq::detail::yaml::text_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I const& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read(bq::detail::yaml::text_of(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read(bq::detail::yaml::text_of(input), options, Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read(bq::detail::yaml::text_of(input), {}, Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I const& input, bq::format::native_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return read<Tree>(input, options);
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return read<Tree>(input, options, allocator);
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::native_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return read<Tree>(input, allocator);
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I>
    requires bq::detail::object_format::document<Tree>
auto read(I const& input, bq::format::interop_t, read_options const& options = {})
    -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read<bq::format::interop_t>(bq::detail::yaml::text_of(input), options,
                                                         Tree());
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, read_options const& options,
          Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read<bq::format::interop_t>(bq::detail::yaml::text_of(input), options,
                                                         Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::yaml::text_input I, class Allocator>
    requires bq::detail::object_format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, bq::format::interop_t, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::yaml::read<bq::format::interop_t>(bq::detail::yaml::text_of(input), {},
                                                         Tree(allocator));
}

} // namespace bq::yaml
