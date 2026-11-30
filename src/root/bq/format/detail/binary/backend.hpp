#pragma once

#include <bq/format/detail/binary/emitter.hpp>
#include <bq/format/detail/binary/interop_reader.hpp>
#include <bq/format/detail/binary/interop_writer.hpp>
#include <bq/format/detail/binary/native_reader.hpp>
#include <bq/format/detail/binary/native_writer.hpp>
#include <bq/format/detail/binary/read.hpp>
#include <bq/format/detail/binary/sink.hpp>
#include <bq/format/error.hpp>
#include <bq/format/profile.hpp>

#include <concepts>
#include <expected>
#include <ranges>
#include <utility>

// The read and write bodies of the item-head Formats: CBOR, MessagePack, UBJSON.
namespace bq::format::detail::binary {

template <class Profile, class Names, template <class, class> class Parser, class Errc, class Tree,
          class I, class Options>
auto read_items(I&& input, Options const& options, Tree root)
    -> std::expected<Tree, bq::format::error> {
    by_profile<Profile, native_reader<Tree>, interop_reader<Tree, Names>> reader(
        std::move(root), options.max_entries);
    auto result = parse_input<Tree, Parser>(std::forward<I>(input), reader, options.max_depth);
    if (!result) {
        return std::unexpected(
            bq::format::error{read_errc_of<Errc>(result.error().errc), result.error().offset});
    }
    return std::move(*result);
}

// Sizes above `Codec::max_size` are `invalid_value`, at the Tree that has them for Interop.
template <class Profile, class Codec, class Names, class Errc, class Tree, class R>
auto write_items(Tree const& tree, R&& out, container_style style = container_style::counted)
    -> std::expected<std::ranges::borrowed_iterator_t<R>, bq::format::write_error> {
    auto sink = make_sink(std::ranges::begin(out), std::ranges::end(out));
    emitter<Codec, decltype(sink)> items(sink, style);
    if constexpr (std::same_as<Profile, profile::native_t>) {
        if (!native_writer(items).write(tree)) {
            return std::unexpected(bq::format::write_error{
                {items.too_large() ? Errc::invalid_value : Errc::sink_full, sink.written()}});
        }
    } else {
        interop_writer<Codec, Names, decltype(items)> writer(items);
        if (!writer.write(tree)) {
            return std::unexpected(bq::format::write_error{
                {writer.invalid() ? Errc::invalid_value : Errc::sink_full, sink.written()},
                writer.failed_tree()});
        }
    }
    return std::move(sink).finish();
}

} // namespace bq::format::detail::binary
