#pragma once

#include <bq/detail/binary.hpp>
#include <bq/format/detail/binary/native_reader.hpp>
#include <bq/format/detail/binary/parser.hpp>
#include <bq/format/detail/binary/source.hpp>

#include <cstddef>
#include <expected>
#include <ranges>
#include <type_traits>
#include <utility>

namespace bq::detail::format::binary {

// A Format's `read_errc` has the enumerators of `parse_errc`; `unsupported_key` is optional.
template <class Errc>
constexpr Errc read_errc_of(parse_errc errc) noexcept {
    switch (errc) {
    case parse_errc::syntax:
        return Errc::syntax;
    case parse_errc::unexpected_end:
        return Errc::unexpected_end;
    case parse_errc::trailing_data:
        return Errc::trailing_data;
    case parse_errc::depth_limit:
        return Errc::depth_limit;
    case parse_errc::entry_limit:
        return Errc::entry_limit;
    case parse_errc::unsupported_key:
        if constexpr (requires { Errc::unsupported_key; }) {
            return Errc::unsupported_key;
        } else {
            return Errc::syntax;
        }
    }
    return Errc::syntax;
}

template <class Codec>
struct codec_parser {
    template <class Source, class Reader>
    using type = parser<Codec, Source, Reader>;
};

template <class Tree, template <class, class> class Parser, class Reader, class Source>
auto read_source(Source& source, Reader& reader, std::size_t max_depth)
    -> std::expected<Tree, parse_failure> {
    Parser<Source, Reader> items(source, reader, max_depth);
    if (!items.parse()) {
        return std::unexpected(items.failure());
    }
    return std::move(reader).result();
}

// ADR 0019: bounded arrays are read whole.
template <class Tree, template <class, class> class Parser, class Reader, byte_element_range I>
auto parse_input(I&& input, Reader& reader, std::size_t max_depth)
    -> std::expected<Tree, parse_failure> {
    if constexpr (std::ranges::contiguous_range<I> && std::ranges::sized_range<I>) {
        contiguous_source source(std::ranges::data(input), std::ranges::size(input));
        return read_source<Tree, Parser>(source, reader, max_depth);
    } else {
        iterator_source source(std::ranges::begin(input), std::ranges::end(input));
        return read_source<Tree, Parser>(source, reader, max_depth);
    }
}

template <class Tree, class Codec, class Reader, byte_element_range I>
auto read_input(I&& input, Reader& reader, std::size_t max_depth)
    -> std::expected<Tree, parse_failure> {
    return parse_input<Tree, codec_parser<Codec>::template type>(std::forward<I>(input), reader,
                                                                 max_depth);
}

} // namespace bq::detail::format::binary
