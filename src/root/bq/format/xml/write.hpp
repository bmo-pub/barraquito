#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml/detail/emitter.hpp>
#include <bq/format/xml/detail/interop_writer.hpp>
#include <bq/format/xml/detail/native_writer.hpp>
#include <bq/format/xml/error.hpp>

#include <cstddef>
#include <expected>
#include <ranges>
#include <utility>

namespace bq::xml {

struct write_options {
    std::size_t indent = 0;
};

} // namespace bq::xml

namespace bq::detail::xml {

template <class Profile, class Emitter>
struct writer_for {
    using type = native_writer<Emitter>;
};

template <class Emitter>
struct writer_for<bq::format::interop_t, Emitter> {
    using type = interop_writer<Emitter>;
};

template <class Profile, class Tree, class R>
auto write(Tree const& tree, R&& out, bq::xml::write_options const& options)
    -> std::expected<std::ranges::borrowed_iterator_t<R>, bq::xml::write_error> {
    auto sink = make_sink(std::ranges::begin(out), std::ranges::end(out));
    emitter emitter(sink, options.indent);
    typename writer_for<Profile, decltype(emitter)>::type writer(emitter);
    if (!writer.write(tree)) {
        return std::unexpected(
            bq::xml::write_error{{writer.error(), sink.written()}, writer.failed_tree()});
    }
    return std::move(sink).finish();
}

} // namespace bq::detail::xml

namespace bq::xml {

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return bq::detail::xml::write<bq::format::native_t>(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::native_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return bq::detail::xml::write<bq::format::native_t>(tree, std::forward<R>(out), options);
}

template <bq::detail::format::document Tree, std::ranges::output_range<char> R>
auto write(Tree const& tree, R&& out, bq::format::interop_t, write_options const& options = {})
    -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
    return bq::detail::xml::write<bq::format::interop_t>(tree, std::forward<R>(out), options);
}

} // namespace bq::xml
