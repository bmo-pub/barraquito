#pragma once

#include <bq/detail/sink.hpp>
#include <bq/doc.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/stream_buffer.hpp>
#include <bq/format/detail/stream_state.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <ios>
#include <istream>
#include <memory>
#include <ostream>
#include <ranges>
#include <streambuf>
#include <string_view>
#include <system_error>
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

template <class I>
concept char_range =
    std::ranges::input_range<I> && std::same_as<std::ranges::range_value_t<I>, char>;

template <class I>
concept contiguous_text =
    char_range<I> && std::ranges::contiguous_range<I> && std::ranges::sized_range<I>;

// ADR 0050: an lvalue `std::istream` or `std::streambuf`, or a type derived from one.
template <class I>
concept istream_source =
    std::is_lvalue_reference_v<I> && !std::is_const_v<std::remove_reference_t<I>> &&
    std::derived_from<std::remove_cvref_t<I>, std::istream>;

template <class I>
concept streambuf_source =
    std::is_lvalue_reference_v<I> && !std::is_const_v<std::remove_reference_t<I>> &&
    std::derived_from<std::remove_cvref_t<I>, std::streambuf>;

template <class Backend, class Tree, class I>
concept readable = document<Tree> && (istream_source<I> || streambuf_source<I> ||
                                      Backend::input::template accepts<I>);

template <class Input>
concept reads_streambuf = requires { requires Input::reads_streambuf; };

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

    static constexpr std::size_t size = 1 + sizeof...(Other);

    template <class Visit>
    static constexpr void for_each(Visit&& visit) {
        visit(std::type_identity<Default>());
        (visit(std::type_identity<Other>()), ...);
    }
};

struct text_input {
    template <class I>
    static constexpr bool accepts = detail::contiguous_text<I>;
    static constexpr bool is_text = true;
};

struct text_output {
    template <class R>
    static constexpr bool accepts = std::ranges::output_range<R, char>;
    using streambuf_sink = bq::detail::streambuf_sink;

    template <class O, class S>
    static auto make_sink(O out, S end) {
        return bq::detail::make_sink(std::move(out), std::move(end));
    }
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

    static constexpr std::string_view name = Backend::name;
    static constexpr auto extensions = Backend::extensions;
    static constexpr bool is_text = Backend::input::is_text;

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

    template <detail::source_document Tree, class R>
        requires detail::writable<Backend, R>
    auto write(Tree const& tree, R&& out, write_options const& options = {}) const
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        return write_range<default_profile, R>(tree, out, options);
    }

    template <detail::source_document Tree, class R, class Profile>
        requires detail::writable<Backend, R> && detail::has_profile<Backend, Profile>
    auto write(Tree const& tree, R&& out, Profile, write_options const& options = {}) const
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        return write_range<Profile, R>(tree, out, options);
    }

    template <detail::source_document Tree>
    auto write(Tree const& tree, std::streambuf& out, write_options const& options = {}) const
        -> std::expected<void, write_error> {
        streambuf_sink sink(out);
        return write_stream<default_profile>(tree, sink, options);
    }

    template <detail::source_document Tree, class Profile>
        requires detail::has_profile<Backend, Profile>
    auto write(Tree const& tree, std::streambuf& out, Profile,
               write_options const& options = {}) const -> std::expected<void, write_error> {
        streambuf_sink sink(out);
        return write_stream<Profile>(tree, sink, options);
    }

    template <detail::source_document Tree>
    auto write(Tree const& tree, std::ostream& out, write_options const& options = {}) const
        -> std::expected<void, write_error> {
        return write_ostream<default_profile>(tree, out, options);
    }

    template <detail::source_document Tree, class Profile>
        requires detail::has_profile<Backend, Profile>
    auto write(Tree const& tree, std::ostream& out, Profile,
               write_options const& options = {}) const -> std::expected<void, write_error> {
        return write_ostream<Profile>(tree, out, options);
    }

private:
    using default_profile = typename profiles::default_profile;

    using streambuf_sink = typename Backend::output::streambuf_sink;

    // A derived root (`doc_view`) is written as its `bq::tree` base, the type of its Children.
    template <class Tree>
    static auto node_of(Tree const& tree) noexcept -> bq::detail::tree_base_t<Tree> const& {
        return tree;
    }

    static write_error sink_full_at(std::size_t offset) {
        return write_error{{Backend::write_errc::sink_full, offset}};
    }

    template <class Profile, class R, class Tree>
    static auto write_range(Tree const& tree, R& out, write_options const& options)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        auto sink = Backend::output::make_sink(std::ranges::begin(out), std::ranges::end(out));
        if (auto written = Backend::template write<Profile>(node_of(tree), sink, options);
            !written) {
            return std::unexpected(std::move(written).error());
        }
        return std::move(sink).finish();
    }

    template <class Profile, class Tree>
    static auto write_stream(Tree const& tree, streambuf_sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        auto written = Backend::template write<Profile>(node_of(tree), sink, options);
        if (written && !sink.finish()) {
            return std::unexpected(sink_full_at(sink.written()));
        }
        return written;
    }

    // ADR 0049: an unformatted output function; the sentry alone may flush (`unitbuf`).
    template <class Profile, class Tree>
    static auto write_ostream(Tree const& tree, std::ostream& out, write_options const& options)
        -> std::expected<void, write_error> {
        std::ostream::sentry const sentry(out);
        if (!sentry) {
            out.setstate(std::ios_base::badbit);
            return std::unexpected(sink_full_at(0));
        }
        streambuf_sink sink(*out.rdbuf());
        auto written = write_stream<Profile>(tree, sink, options);
        if (sink.failed()) {
            out.setstate(std::ios_base::badbit);
        }
        return written;
    }

    static read_error io_error_at(std::size_t offset) {
        read_error error{};
        error.code = std::make_error_code(std::errc::io_error);
        error.offset = offset;
        return error;
    }

    // ADR 0050: the whole stream in the thread's buffer, given to the backend as a view.
    template <class Profile, class Tree>
    static auto read_buffered(detail::stream_buffer const& buffer, read_options const& options,
                              Tree root) -> std::expected<Tree, read_error> {
        if constexpr (Backend::input::is_text) {
            return Backend::template read<Profile>(buffer.text(), options, std::move(root));
        } else {
            return Backend::template read<Profile>(buffer.bytes(), options, std::move(root));
        }
    }

    template <class Profile, class Tree>
    static auto read_streambuf(std::streambuf& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        if constexpr (detail::reads_streambuf<typename Backend::input>) {
            return Backend::template read<Profile>(input, options, std::move(root));
        } else {
            detail::stream_buffer_lease lease;
            lease.buffer().read_to_end(input);
            return read_buffered<Profile>(lease.buffer(), options, std::move(root));
        }
    }

    // ADR 0050: an unformatted input function.
    template <class Profile, class Tree>
    static auto read_istream(std::istream& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        std::istream::sentry const sentry(input, true);
        if (!sentry) {
            input.setstate(std::ios_base::failbit);
            return std::unexpected(io_error_at(0));
        }
        if constexpr (detail::reads_streambuf<typename Backend::input>) {
            return Backend::template read<Profile>(*input.rdbuf(), options, std::move(root));
        } else {
            detail::stream_buffer_lease lease;
            try {
                lease.buffer().read_to_end(*input.rdbuf());
            } catch (...) {
                detail::set_badbit(input);
                return std::unexpected(io_error_at(lease.buffer().size()));
            }
            input.setstate(std::ios_base::eofbit);
            return read_buffered<Profile>(lease.buffer(), options, std::move(root));
        }
    }

    template <class Profile, class Tree, class I>
    static auto read_as(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        constexpr bool text = Backend::input::is_text;
        if constexpr (detail::istream_source<I>) {
            return read_istream<Profile>(input, options, std::move(root));
        } else if constexpr (detail::streambuf_source<I>) {
            return read_streambuf<Profile>(input, options, std::move(root));
        } else if constexpr (text && std::is_bounded_array_v<std::remove_cvref_t<I>>) {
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
