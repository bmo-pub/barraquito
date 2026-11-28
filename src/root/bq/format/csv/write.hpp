#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/csv/detail/emitter.hpp>
#include <bq/format/csv/error.hpp>
#include <bq/format/detail/document.hpp>

#include <cassert>
#include <expected>
#include <ranges>
#include <utility>

namespace bq::csv {

enum class line_ending { crlf, lf };

enum class quoting { minimal, all };

struct write_options {
    bool header = true;
    char separator = ',';
    csv::line_ending line_ending = line_ending::crlf;
    csv::quoting quoting = quoting::minimal;
};

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    assert(options.separator != '"' && options.separator != '\r' && options.separator != '\n');
    auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
    bq::detail::csv::emitter emitter(
        sink, {.separator = options.separator,
               .line_end = options.line_ending == line_ending::crlf ? "\r\n" : "\n",
               .quote_all = options.quoting == quoting::all,
               .header = options.header});
    if (!emitter.write(tree)) {
        return std::unexpected(
            write_error{{emitter.error(), sink.written()}, emitter.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::csv
