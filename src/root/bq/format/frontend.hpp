#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/document.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::format {

namespace detail {

// A `char[N]` loses only a last '\0', so a string literal reads as written (ADR 0032).
template <std::size_t N>
constexpr std::string_view array_text(char const (&input)[N]) noexcept {
    std::string_view text(input, N);
    if (text.ends_with('\0')) {
        text.remove_suffix(1);
    }
    return text;
}

template <class Backend, class Tree, class I>
concept readable = document<Tree> && Backend::input::template accepts<I>;

template <class Backend, class R>
concept writable = Backend::output::template accepts<R>;

template <class Backend, class Profile>
concept has_profile = Backend::profiles::template contains<Profile>;

} // namespace detail

template <class Default, class... Other>
struct profiles {
    using default_profile = Default;

    template <class P>
    static constexpr bool contains = std::same_as<P, Default> || (std::same_as<P, Other> || ...);
};

struct text_input {
    template <class I>
    static constexpr bool accepts =
        std::ranges::contiguous_range<I> && std::ranges::sized_range<I> &&
        std::same_as<std::ranges::range_value_t<I>, char>;
    static constexpr bool is_text = true;
};

struct text_output {
    template <class R>
    static constexpr bool accepts = std::ranges::output_range<R, char>;
};

template <class Backend>
class frontend {
public:
    using read_options = typename Backend::read_options;
    using profiles = typename Backend::profiles;
    using read_error = typename Backend::read_error;
    using write_options = typename Backend::write_options;
    using write_error = typename Backend::write_error;
    using read_errc = typename Backend::read_errc;
    using write_errc = typename Backend::write_errc;

    template <class Tree = bq::doc, class I>
        requires detail::readable<Backend, Tree, I>
    auto read(I&& input, read_options const& options = {}) const
        -> std::expected<Tree, read_error> {
        return read_as<default_profile>(std::forward<I>(input), options, Tree());
    }

    template <class Tree = bq::doc, class I, class Allocator>
        requires detail::readable<Backend, Tree, I> && std::uses_allocator_v<Tree, Allocator>
    auto read(I&& input, read_options const& options, Allocator const& allocator) const
        -> std::expected<Tree, read_error> {
        return read_as<default_profile>(std::forward<I>(input), options, Tree(allocator));
    }

    template <class Tree = bq::doc, class I, class Allocator>
        requires detail::readable<Backend, Tree, I> && std::uses_allocator_v<Tree, Allocator>
    auto read(I&& input, Allocator const& allocator) const -> std::expected<Tree, read_error> {
        return read_as<default_profile>(std::forward<I>(input), {}, Tree(allocator));
    }

    template <class Tree = bq::doc, class I, class Profile>
        requires detail::readable<Backend, Tree, I> && detail::has_profile<Backend, Profile>
    auto read(I&& input, Profile, read_options const& options = {}) const
        -> std::expected<Tree, read_error> {
        return read_as<Profile>(std::forward<I>(input), options, Tree());
    }

    template <class Tree = bq::doc, class I, class Profile, class Allocator>
        requires detail::readable<Backend, Tree, I> && detail::has_profile<Backend, Profile> &&
                 std::uses_allocator_v<Tree, Allocator>
    auto read(I&& input, Profile, read_options const& options, Allocator const& allocator) const
        -> std::expected<Tree, read_error> {
        return read_as<Profile>(std::forward<I>(input), options, Tree(allocator));
    }

    template <class Tree = bq::doc, class I, class Profile, class Allocator>
        requires detail::readable<Backend, Tree, I> && detail::has_profile<Backend, Profile> &&
                 std::uses_allocator_v<Tree, Allocator>
    auto read(I&& input, Profile, Allocator const& allocator) const
        -> std::expected<Tree, read_error> {
        return read_as<Profile>(std::forward<I>(input), {}, Tree(allocator));
    }

    template <detail::document Tree, class R>
        requires detail::writable<Backend, R>
    auto write(Tree const& tree, R&& out, write_options const& options = {}) const
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        return Backend::template write<default_profile>(tree, std::forward<R>(out), options);
    }

    template <detail::document Tree, class R, class Profile>
        requires detail::writable<Backend, R> && detail::has_profile<Backend, Profile>
    auto write(Tree const& tree, R&& out, Profile, write_options const& options = {}) const
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        return Backend::template write<Profile>(tree, std::forward<R>(out), options);
    }

private:
    using default_profile = typename profiles::default_profile;

    template <class Profile, class Tree, class I>
    static auto read_as(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        constexpr bool text = Backend::input::is_text;
        if constexpr (text && std::is_bounded_array_v<std::remove_cvref_t<I>>) {
            return Backend::template read<Profile>(detail::array_text(input), options,
                                                   std::move(root));
        } else if constexpr (text && std::ranges::contiguous_range<I> &&
                             std::ranges::sized_range<I>) {
            return Backend::template read<Profile>(
                std::string_view(std::ranges::data(input), std::ranges::size(input)), options,
                std::move(root));
        } else {
            return Backend::template read<Profile>(std::forward<I>(input), options,
                                                   std::move(root));
        }
    }
};

} // namespace bq::format
