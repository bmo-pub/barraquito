#pragma once

#include <bq/format/bson/detail/interop_writer.hpp>
#include <bq/format/bson/detail/native_writer.hpp>
#include <bq/format/bson/detail/sink.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>

#include <cstdint>
#include <expected>
#include <ranges>
#include <utility>
#include <vector>

namespace bq::bson {

struct write_options {};

} // namespace bq::bson

namespace bq::detail::bson {

// ADR 0037: measure (no output on failure), then write with the measured sizes.
template <template <class> class Writer, class Tree, class R>
auto write_measured(Tree const& tree, R&& out)
    -> std::expected<std::ranges::borrowed_iterator_t<R>, bq::bson::write_error> {
    std::vector<std::uint32_t> sizes;
    counting_sink counter;
    element_sink<counting_sink, pass::measure> measured(counter, sizes);
    Writer<decltype(measured)> measure(measured);
    if (!measure.write(tree)) {
        return std::unexpected(bq::bson::write_error{{measure.failure(), 0}, measure.failed_tree()});
    }
    auto sink = format::binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    element_sink<decltype(sink), pass::write> output(sink, sizes);
    if (!Writer<decltype(output)>(output).write(tree)) {
        return std::unexpected(
            bq::bson::write_error{{bq::bson::write_errc::sink_full, sink.written()}});
    }
    return std::move(sink).finish();
}

} // namespace bq::detail::bson

namespace bq::bson {

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return bq::detail::bson::write_measured<bq::detail::bson::native_writer>(tree,
                                                                             std::forward<R>(out));
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return write(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, bq::detail::format::binary::byte_output R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return bq::detail::bson::write_measured<bq::detail::bson::interop_writer>(tree,
                                                                              std::forward<R>(out));
}

} // namespace bq::bson
