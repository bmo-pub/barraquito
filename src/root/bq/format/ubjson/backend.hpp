#pragma once

#include <bq/format/bytes_io.hpp>
#include <bq/format/detail/binary/backend.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/ubjson/detail/codec.hpp>
#include <bq/format/ubjson/detail/names.hpp>
#include <bq/format/ubjson/detail/parser.hpp>
#include <bq/format/ubjson/error.hpp>
#include <bq/format/ubjson/options.hpp>

#include <array>
#include <concepts>
#include <expected>
#include <ranges>
#include <string_view>
#include <utility>

namespace bq::format::ubjson::detail {

constexpr format::detail::binary::container_style
container_style_of(write_options const& options) noexcept {
    return options.optimization == optimization::none
               ? format::detail::binary::container_style::end_marked
               : format::detail::binary::container_style::counted;
}

} // namespace bq::format::ubjson::detail

namespace bq::format::ubjson {

struct backend {
    static constexpr std::string_view name = "ubjson";
    static constexpr std::array<std::string_view, 2> extensions{"ubj", "ubjson"};
    using read_options = ubjson::read_options;
    using write_options = ubjson::write_options;
    using read_error = ubjson::read_error;
    using write_error = ubjson::write_error;
    using read_errc = ubjson::read_errc;
    using write_errc = ubjson::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::bytes_input;
    using output = format::bytes_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        constexpr bool interop = std::same_as<Profile, profile::interop_t>;
        return format::detail::binary::read_items<
            Profile, detail::interop_names, detail::parser_of<interop>::template type, read_errc>(
            std::forward<I>(input), options, std::move(root));
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        return format::detail::binary::write_items<Profile, detail::codec, detail::interop_names,
                                                   write_errc>(tree, sink,
                                                               detail::container_style_of(options));
    }
};

} // namespace bq::format::ubjson
