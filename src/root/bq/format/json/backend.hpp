#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/json/detail/emitter.hpp>
#include <bq/format/json/detail/interop_builder.hpp>
#include <bq/format/json/detail/interop_writer.hpp>
#include <bq/format/json/detail/native_builder.hpp>
#include <bq/format/json/detail/native_writer.hpp>
#include <bq/format/json/detail/parser.hpp>
#include <bq/format/json/error.hpp>
#include <bq/format/json/options.hpp>
#include <bq/format/profile.hpp>

#include <concepts>
#include <expected>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::format::json::detail {

inline read_errc read_errc_of(parse_errc errc) noexcept {
    switch (errc) {
    case parse_errc::syntax:
        return read_errc::syntax;
    case parse_errc::unexpected_end:
        return read_errc::unexpected_end;
    case parse_errc::depth_limit:
        return read_errc::depth_limit;
    case parse_errc::builder:
        return read_errc::entry_limit;
    }
    return read_errc::syntax;
}

template <class Profile, class Tree, class I, class S>
auto read(I it, S end, read_options const& options, Tree root) -> std::expected<Tree, read_error> {
    format::detail::by_profile<Profile, native_builder<Tree>, interop_builder<Tree>> builder(
        std::move(root), options.max_entries);
    parser parser(std::move(it), std::move(end), builder, options.max_depth);
    if (!parser.parse()) {
        auto const& [errc, at] = parser.failure();
        return std::unexpected(read_error{{read_errc_of(errc), at.offset}, at.line, at.column});
    }
    return std::move(builder).result();
}

struct char_input {
    template <class I>
    static constexpr bool accepts =
        std::ranges::input_range<I> && std::same_as<std::ranges::range_value_t<I>, char>;
    static constexpr bool is_text = true;
};

} // namespace bq::format::json::detail

namespace bq::format::json {

struct backend {
    using read_options = json::read_options;
    using write_options = json::write_options;
    using read_error = json::read_error;
    using write_error = json::write_error;
    using read_errc = json::read_errc;
    using write_errc = json::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = detail::char_input;
    using output = format::text_output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        if constexpr (std::same_as<std::remove_cvref_t<I>, std::string_view>) {
            return detail::read<Profile>(input.data(), input.data() + input.size(), options,
                                         std::move(root));
        } else {
            return detail::read<Profile>(std::ranges::begin(input), std::ranges::end(input),
                                         options, std::move(root));
        }
    }

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const& options)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
        if constexpr (std::same_as<Profile, profile::native_t>) {
            detail::emitter emitter(sink, options.indent);
            if (!detail::native_writer(emitter).write(tree)) {
                return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
            }
        } else {
            detail::emitter<decltype(sink), detail::string_escapes::wtf8> emitter(sink,
                                                                                  options.indent);
            detail::interop_writer writer(emitter);
            if (!writer.write(tree)) {
                return std::unexpected(
                    write_error{{writer.error(), sink.written()}, writer.failed_tree()});
            }
        }
        return std::move(sink).finish();
    }
};

} // namespace bq::format::json
