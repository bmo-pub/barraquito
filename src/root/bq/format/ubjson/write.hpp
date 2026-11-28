#pragma once

#include <bq/format/detail/binary/emitter.hpp>
#include <bq/format/detail/binary/interop_writer.hpp>
#include <bq/format/detail/binary/native_writer.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/ubjson/detail/codec.hpp>
#include <bq/format/ubjson/detail/names.hpp>
#include <bq/format/ubjson/error.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq::ubjson {

enum class optimization { count, none };

struct write_options {
    ubjson::optimization optimization = optimization::count;
};

} // namespace bq::ubjson

namespace bq::detail::ubjson {

constexpr format::binary::container_style
container_style_of(bq::ubjson::write_options const& options) noexcept {
    return options.optimization == bq::ubjson::optimization::none
               ? format::binary::container_style::end_marked
               : format::binary::container_style::counted;
}

} // namespace bq::detail::ubjson

namespace bq::ubjson {

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    namespace binary = bq::detail::format::binary;
    auto sink = binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    binary::emitter<bq::detail::ubjson::codec, decltype(sink)> emitter(
        sink, bq::detail::ubjson::container_style_of(options));
    if (!binary::native_writer(emitter).write(tree)) {
        return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
    }
    return std::move(sink).finish();
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return write(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    namespace binary = bq::detail::format::binary;
    using bq::detail::ubjson::codec;
    auto sink = binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    binary::emitter<codec, decltype(sink)> emitter(sink,
                                                   bq::detail::ubjson::container_style_of(options));
    binary::interop_writer<codec, bq::detail::ubjson::interop_names, decltype(emitter)> writer(
        emitter);
    if (!writer.write(tree)) {
        return std::unexpected(write_error{
            {writer.invalid() ? write_errc::invalid_value : write_errc::sink_full, sink.written()},
            writer.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::ubjson
