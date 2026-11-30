#pragma once

#include <bq/detail/binary.hpp>
#include <bq/format/bson/detail/interop_builder.hpp>
#include <bq/format/bson/detail/interop_writer.hpp>
#include <bq/format/bson/detail/native_builder.hpp>
#include <bq/format/bson/detail/native_writer.hpp>
#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/bson/detail/sink.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/bson/options.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/detail/binary/read.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <ranges>
#include <utility>
#include <vector>

namespace bq::format::bson::detail {

template <class Tree, class Builder, class I>
auto read_with(I&& input, Builder& builder, std::size_t max_depth)
    -> std::expected<Tree, read_error> {
    auto result = format::detail::binary::parse_input<Tree, parser>(std::forward<I>(input), builder,
                                                                    max_depth);
    if (!result) {
        return std::unexpected(read_error{result.error().errc, result.error().offset});
    }
    return std::move(*result);
}

// ADR 0037: measure (no output on failure), then write with the measured sizes.
template <template <class> class Writer, class Tree, class R>
auto write_measured(Tree const& tree, R&& out)
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    std::vector<std::uint32_t> sizes;
    counting_sink counter;
    element_sink<counting_sink, pass::measure> measured(counter, sizes);
    Writer<decltype(measured)> measure(measured);
    if (!measure.write(tree)) {
        return std::unexpected(write_error{{measure.failure(), 0}, measure.failed_tree()});
    }
    auto sink = format::detail::binary::make_sink(std::ranges::begin(out), std::ranges::end(out));
    element_sink<decltype(sink), pass::write> output(sink, sizes);
    if (!Writer<decltype(output)>(output).write(tree)) {
        return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
    }
    return std::move(sink).finish();
}

} // namespace bq::format::bson::detail

namespace bq::format::bson {

struct backend {
    using read_options = bson::read_options;
    using write_options = bson::write_options;
    using read_error = bson::read_error;
    using write_error = bson::write_error;
    using read_errc = bson::read_errc;
    using write_errc = bson::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::bytes_input;
    using output = format::bytes_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        format::detail::by_profile<Profile, detail::native_builder<Tree>,
                                   detail::interop_builder<Tree>>
            builder(std::move(root), options.max_entries);
        return detail::read_with<Tree>(std::forward<I>(input), builder, options.max_depth);
    }

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const&)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        if constexpr (std::same_as<Profile, profile::native_t>) {
            return detail::write_measured<detail::native_writer>(tree, std::forward<R>(out));
        } else {
            return detail::write_measured<detail::interop_writer>(tree, std::forward<R>(out));
        }
    }
};

} // namespace bq::format::bson
