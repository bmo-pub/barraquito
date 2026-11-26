#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml/detail/emitter.hpp>
#include <bq/format/toml/detail/interop_writer.hpp>
#include <bq/format/toml/detail/native_writer.hpp>
#include <bq/format/toml/error.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq::toml {

// ADR 0021: the layout is fixed.
struct write_options {};

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::toml::emitter emitter(sink);
    if (!bq::detail::toml::native_writer(emitter).write(tree)) {
        return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
    }
    return std::move(sink).finish();
}

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return write(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::toml::emitter emitter(sink);
    bq::detail::toml::interop_writer writer(emitter);
    if (!writer.write(tree)) {
        return std::unexpected(write_error{{writer.error(), sink.written()}, writer.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::toml
