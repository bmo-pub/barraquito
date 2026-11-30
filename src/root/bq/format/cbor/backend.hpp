#pragma once

#include <bq/format/bytes_io.hpp>
#include <bq/format/cbor/detail/codec.hpp>
#include <bq/format/cbor/detail/names.hpp>
#include <bq/format/cbor/error.hpp>
#include <bq/format/cbor/options.hpp>
#include <bq/format/detail/binary/backend.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq::format::cbor {

struct backend {
    using read_options = cbor::read_options;
    using write_options = cbor::write_options;
    using read_error = cbor::read_error;
    using write_error = cbor::write_error;
    using read_errc = cbor::read_errc;
    using write_errc = cbor::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::bytes_input;
    using output = format::bytes_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        return format::detail::binary::read_items<
            Profile, detail::interop_names,
            format::detail::binary::codec_parser<detail::codec>::template type, read_errc>(
            std::forward<I>(input), options, std::move(root));
    }

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const&)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        return format::detail::binary::write_items<Profile, detail::codec, detail::interop_names,
                                                   write_errc>(tree, std::forward<R>(out));
    }
};

} // namespace bq::format::cbor
