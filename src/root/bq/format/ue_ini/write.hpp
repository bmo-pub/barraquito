#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/ue_ini/detail/emitter.hpp>
#include <bq/format/ue_ini/error.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq::ue_ini {

// ADR 0021: the layout is fixed.
struct write_options {};

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::ue_ini::emitter emitter(sink);
    if (!emitter.write(tree)) {
        return std::unexpected(
            write_error{{emitter.error(), sink.written()}, emitter.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::ue_ini
