#pragma once

#include <bq/detail/json/emitter.hpp>
#include <bq/detail/json/text_check.hpp>
#include <bq/detail/object_format/walker.hpp>

#include <cstddef>
#include <expected>
#include <ranges>

namespace bq::json {

struct write_options {
    std::size_t indent = 0;
};

enum class write_errc { sink_full };

struct write_error {
    write_errc errc;
    std::size_t offset;

    friend constexpr bool operator==(write_error const&, write_error const&) noexcept = default;
};

template <bq::detail::object_format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    bq::detail::json::emitter emitter(std::ranges::begin(out), std::ranges::end(out),
                                      options.indent);
    if (!bq::detail::object_format::walk(tree, emitter, bq::detail::json::is_text)) {
        return std::unexpected(write_error{write_errc::sink_full, emitter.written()});
    }
    return std::move(emitter).position();
}

} // namespace bq::json
