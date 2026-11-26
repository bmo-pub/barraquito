#pragma once

#include <bq/format/detail/binary/emitter.hpp>
#include <bq/format/detail/binary/interop_writer.hpp>
#include <bq/format/detail/binary/native_writer.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/msgpack/detail/codec.hpp>
#include <bq/format/msgpack/detail/names.hpp>
#include <bq/format/msgpack/error.hpp>
#include <bq/format/profile.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq::msgpack {

struct write_options {};

// Sizes above 2^32 - 1 are `invalid_value`, at the Tree that has them for Interop.
template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    namespace binary = bq::detail::format::binary;
    auto sink = binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    binary::emitter<bq::detail::msgpack::codec, decltype(sink)> emitter(sink);
    if (!binary::native_writer(emitter).write(tree)) {
        return std::unexpected(
            write_error{{emitter.too_large() ? write_errc::invalid_value : write_errc::sink_full,
                         sink.written()}});
    }
    return std::move(sink).finish();
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return write(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    namespace binary = bq::detail::format::binary;
    using bq::detail::msgpack::codec;
    auto sink = binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    binary::emitter<codec, decltype(sink)> emitter(sink);
    binary::interop_writer<codec, bq::detail::msgpack::interop_names, decltype(emitter)> writer(
        emitter);
    if (!writer.write(tree)) {
        return std::unexpected(write_error{
            {writer.invalid() ? write_errc::invalid_value : write_errc::sink_full, sink.written()},
            writer.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::msgpack
