#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/detail/interop_walker.hpp>
#include <bq/format/detail/walker.hpp>
#include <bq/format/json/detail/emitter.hpp>
#include <bq/format/json/detail/interop_sink.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/format/profile.hpp>

#include <cstddef>
#include <expected>
#include <ranges>

namespace bq::json {

struct write_options {
    std::size_t indent = 0;
};

enum class write_errc { sink_full, invalid_value, invalid_text };

struct write_error {
    write_errc errc;
    std::size_t offset;
    void const* tree = nullptr;

    friend constexpr bool operator==(write_error const&, write_error const&) noexcept = default;
};

template <bq::detail::object_format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::json::emitter emitter(sink, options.indent);
    if (!bq::detail::object_format::walk(tree, emitter, bq::detail::json::is_text,
                                         bq::detail::json::max_text_size)) {
        return std::unexpected(write_error{write_errc::sink_full, sink.written()});
    }
    return std::move(sink).finish();
}

template <bq::detail::object_format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return write(tree, std::forward<R>(out), options);
}

template <bq::detail::object_format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    using bq::detail::object_format::interop_failure;
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::json::emitter<decltype(sink), bq::detail::json::string_escapes::wtf8> emitter(
        sink, options.indent);
    bq::detail::json::interop_sink interop_sink(emitter);
    bq::detail::object_format::interop_walker walker(interop_sink);
    if (!walker.walk(tree)) {
        auto const errc =
            walker.failure() == interop_failure::invalid_value  ? write_errc::invalid_value
            : walker.failure() == interop_failure::invalid_text ? write_errc::invalid_text
                                                                : write_errc::sink_full;
        return std::unexpected(write_error{errc, sink.written(), walker.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::json
