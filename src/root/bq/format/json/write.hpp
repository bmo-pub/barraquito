#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/json/detail/emitter.hpp>
#include <bq/format/json/detail/interop_writer.hpp>
#include <bq/format/json/detail/native_writer.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/format/json/error.hpp>
#include <bq/format/profile.hpp>

#include <cstddef>
#include <expected>
#include <ranges>

namespace bq::json {

struct write_options {
    std::size_t indent = 0;
};

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::json::emitter emitter(sink, options.indent);
    if (!bq::detail::json::native_writer(emitter).write(tree)) {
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
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::json::emitter<decltype(sink), bq::detail::json::string_escapes::wtf8> emitter(
        sink, options.indent);
    bq::detail::json::interop_writer writer(emitter);
    if (!writer.write(tree)) {
        return std::unexpected(write_error{{writer.error(), sink.written()}, writer.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::json
