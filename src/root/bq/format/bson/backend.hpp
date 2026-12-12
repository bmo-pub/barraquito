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
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <ranges>
#include <string_view>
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

// BSON prefixes each document with its size: measure first (no output on failure), then write
// with the measured sizes. Both passes get the same `writer_args`, so their sizes agree.
template <template <class> class Writer, class Tree, class Sink, class... WriterArgs>
auto write_measured(Tree const& tree, Sink& sink, WriterArgs const&... writer_args)
    -> std::expected<void, write_error> {
    std::vector<std::uint32_t> sizes;
    counting_sink counter;
    element_sink<counting_sink, pass::measure> measured(counter, sizes);
    Writer<decltype(measured)> measure(measured, writer_args...);
    if (!measure.write(tree)) {
        return std::unexpected(write_error{{measure.failure(), 0}, measure.failed_tree()});
    }
    element_sink<Sink, pass::write> output(sink, sizes);
    if (!Writer<decltype(output)>(output, writer_args...).write(tree)) {
        return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
    }
    return {};
}

} // namespace bq::format::bson::detail

namespace bq::format::bson {

struct backend {
    static constexpr std::string_view name = "bson";
    static constexpr std::array<std::string_view, 1> extensions{"bson"};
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

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if constexpr (std::same_as<Profile, profile::native_t>) {
            return detail::write_measured<detail::native_writer>(tree, sink, options.text_limit);
        } else {
            return detail::write_measured<detail::interop_writer>(tree, sink);
        }
    }
};

} // namespace bq::format::bson
