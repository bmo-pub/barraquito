#pragma once

#include <bq/detail/binary.hpp>
#include <bq/doc_view.hpp>
#include <bq/flexarray.hpp>
#include <bq/format/bqd.hpp>
#include <bq/format/bqd/detail/parser.hpp>
#include <bq/format/bqd/detail/sink.hpp>
#include <bq/format/bqd/detail/tree_builder.hpp>
#include <bq/format/bqd/detail/writer.hpp>
#include <bq/format/bqz/detail/block_feed.hpp>
#include <bq/format/bqz/detail/compressing_sink.hpp>
#include <bq/format/bqz/detail/frame.hpp>
#include <bq/format/bqz/detail/frame_reader.hpp>
#include <bq/format/bqz/detail/parallel_read.hpp>
#include <bq/format/bqz/detail/parallel_view.hpp>
#include <bq/format/bqz/detail/parallel_write.hpp>
#include <bq/format/bqz/error.hpp>
#include <bq/format/bqz/options.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <memory_resource>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq::format::bqz {

namespace detail {

struct sink_types : format::bytes_output {
    using streambuf_sink = bqd::detail::streambuf_sink;
};

constexpr bqd::write_options bqd_options(write_options const& options) noexcept {
    return {.max_alignment = options.max_alignment, .max_run = options.max_run};
}

constexpr bool valid(write_options const& options) noexcept {
    return std::has_single_bit(options.max_alignment) &&
           options.max_alignment <= bqd::detail::max_alignment && options.acceleration >= 1 &&
           options.acceleration <= max_acceleration &&
           block_descriptor(options.block_size).has_value();
}

constexpr bqd::read_options bqd_options(read_options const& options) noexcept {
    return {.max_depth = options.max_depth, .max_entries = options.max_entries};
}

inline read_error frame_failure(frame_error const& error) {
    return {error.code, error.offset};
}

inline read_error raw_failure(read_error const& error) {
    return {static_cast<read_errc>(error.code.value()), error.offset};
}

// A frame error first: the parser stopped because the reader did.
inline std::optional<read_error> failure(frame_reader const& reader,
                                         std::expected<void, bqd::read_error> const& parsed) {
    if (reader.error()) {
        return frame_failure(*reader.error());
    }
    if (!parsed) {
        return raw_failure(parsed.error());
    }
    return std::nullopt;
}

// One frame with a content size and one block: an exact buffer and bqd's span parser. Nothing
// (and the general path) when the block does not decode to exactly the content size.
template <class Tree>
auto read_single_block(std::span<std::byte const> input, read_options const& options,
                       bqd::read_options const& raw_options, std::uint64_t content_size,
                       Tree& root) -> std::optional<std::expected<Tree, read_error>> {
    frame_reader reader(input, options.max_size);
    if (!reader.next()) {
        return std::nullopt;
    }
    auto const size = static_cast<std::size_t>(content_size);
    std::unique_ptr<std::byte[]> const raw(new std::byte[size]);
    auto const decoded = reader.decode(raw.get(), size);
    if (!decoded || *decoded != size) {
        return std::nullopt;
    }
    Tree tree(std::move(root));
    bqd::detail::tree_builder<Tree> builder(tree);
    auto const parsed =
        bqd::detail::parse(std::span<std::byte const>(raw.get(), size), raw_options, builder);
    if (parsed) {
        reader.next();
    }
    if (auto const error = failure(reader, parsed)) {
        return std::unexpected(*error);
    }
    return std::move(tree);
}

// Helpers decode blocks ahead while this thread parses.
template <class Tree>
auto read_parallel(std::span<std::byte const> input, read_options const& options,
                   frame_index const& index, bq::detail::thread_plan const& plan, Tree root)
    -> std::expected<Tree, read_error> {
    frame_reader reader(input, options.max_size);
    parallel_feed feed(reader, index, plan.executor.get(), plan.threads);
    bqd::detail::tree_builder<Tree> builder(root);
    auto const parsed = bqd::detail::parse(feed, bqd_options(options), builder);
    feed.finish();
    if (auto const error = failure(reader, parsed)) {
        return std::unexpected(*error);
    }
    return root;
}

template <class Tree>
auto read_frames(std::span<std::byte const> input, read_options const& options, Tree root)
    -> std::expected<Tree, read_error> {
    auto const index = index_frames(input, options.max_size, options.threads != 1);
    if (index.size_error) {
        return std::unexpected(frame_failure(*index.size_error));
    }
    auto const raw_options = bqd_options(options);
    if (!index.error && index.data_frames == 1 && index.block_count == 1 && index.total &&
        *index.total <= index.largest_block_maximum) {
        if (auto shortcut = read_single_block(input, options, raw_options, *index.total, root)) {
            return std::move(*shortcut);
        }
    }
    if (auto const plan = read_threads(options.threads, index); plan.threads > 1) {
        return read_parallel(input, options, index, plan, std::move(root));
    }
    frame_reader reader(input, options.max_size);
    block_feed feed(reader, index.total, options.max_size, index.largest_block_maximum);
    bqd::detail::tree_builder<Tree> builder(root);
    auto const parsed = bqd::detail::parse(feed, raw_options, builder);
    if (!reader.error() && !parsed && parsed.error().code == bqd::read_errc::unexpected_end &&
        !feed.ended() && !index.total) {
        // A length or count past the raw bytes the stream may still have.
        if (options.max_size != 0) {
            return std::unexpected(read_error{read_errc::size_limit, options.max_size});
        }
        if (feed.drain()) {
            return std::unexpected(read_error{read_errc::unexpected_end, reader.raw_size()});
        }
    }
    if (auto const error = failure(reader, parsed)) {
        return std::unexpected(*error);
    }
    return root;
}

// An LZ4 block decodes to less than 256 bytes per input byte, so a frame that claims more than
// this cannot be valid.
constexpr bool decodable(std::uint64_t raw_size, std::size_t input_size) noexcept {
    return raw_size / 256 < input_size && raw_size <= std::numeric_limits<std::size_t>::max();
}

// The whole raw stream in one buffer. With every content size known and plausible, one buffer of
// the total, decoded in parallel when `threads` allows; else, and on any parallel failure, the
// serial reader into a buffer that doubles.
inline auto decode_frames(std::span<std::byte const> input, read_options const& options)
    -> std::expected<flexarray<std::byte>, read_error> {
    auto const index = index_frames(input, options.max_size, options.threads != 1);
    if (index.size_error) {
        return std::unexpected(frame_failure(*index.size_error));
    }
    flexarray<std::byte> raw;
    bool const exact = index.total && decodable(*index.total, input.size());
    if (exact) {
        raw.resize(static_cast<std::size_t>(*index.total));
        parallel_view parallel(input, index);
        if (auto const plan = parallel.plan(options.threads);
            plan.threads > 1 && parallel.decode(raw.data(), plan)) {
            return raw;
        }
    }
    frame_reader reader(input, options.max_size);
    std::size_t at = 0;
    while (reader.next()) {
        if (!exact && raw.size() - at < reader.bound()) {
            auto grown = std::max(at + reader.bound(), 2 * raw.size());
            if (options.max_size != 0) {
                grown = std::min(grown, options.max_size);
            }
            raw.resize(grown);
        }
        auto const size = reader.decode(raw.data() + at, raw.size() - at);
        if (!size) {
            break;
        }
        at += *size;
    }
    if (reader.error()) {
        return std::unexpected(frame_failure(*reader.error()));
    }
    if (at != raw.size()) {
        raw.resize(at);
    }
    return raw;
}

} // namespace detail

struct backend {
    static constexpr std::string_view name = "bqz";
    static constexpr std::array<std::string_view, 1> extensions{"bqz"};
    using read_options = bqz::read_options;
    using write_options = bqz::write_options;
    using read_error = bqz::read_error;
    using write_error = bqz::write_error;
    using read_errc = bqz::read_errc;
    using write_errc = bqz::write_errc;
    using profiles = format::profiles<profile::native_t>;
    using input = format::bytes_input;
    using output = detail::sink_types;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        if constexpr (std::ranges::contiguous_range<I> && std::ranges::sized_range<I>) {
            return detail::read_frames(bq::detail::byte_span(input), options, std::move(root));
        } else {
            std::vector<std::byte> bytes;
            for (auto&& element : input) {
                bytes.push_back(static_cast<std::byte>(element));
            }
            return detail::read_frames(std::span<std::byte const>(bytes), options,
                                       std::move(root));
        }
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!detail::valid(options)) {
            return std::unexpected(write_error{{write_errc::invalid_option, 0}});
        }
        auto const raw_options = detail::bqd_options(options);
        bqd::detail::counting_sink counter;
        bqd::detail::writer<bqd::detail::counting_sink>(counter, raw_options).root(tree);

        auto const header =
            detail::frame_header(*detail::block_descriptor(options.block_size), counter.written(),
                                 options.content_checksum);
        if (!sink.put_bytes({reinterpret_cast<char const*>(header.data()), header.size()})) {
            return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
        }
        auto const acceleration = static_cast<int>(options.acceleration);
        auto const plan =
            detail::write_threads(options.threads, counter.written(), options.block_size);
        auto const written = [&]<class Raw>(Raw& raw) {
            return bqd::detail::writer<Raw>(raw, raw_options).root(tree) && raw.finish();
        };
        bool const complete = [&] {
            if (plan.threads > 1) {
                detail::parallel_compressing_sink<Sink> raw(sink, options.block_size, acceleration,
                                                            plan.executor.get(), plan.threads,
                                                            options.content_checksum);
                return written(raw);
            }
            detail::compressing_sink<Sink> raw(sink, options.block_size, acceleration,
                                            options.content_checksum);
            return written(raw);
        }();
        if (!complete) {
            return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
        }
        return {};
    }
};

class frontend : public format::frontend<backend> {
public:
    template <class Input>
        requires bqd::detail::owned_view_input<Input> || bqd::detail::borrowed_view_input<Input>
    [[nodiscard]] auto
    view(Input&& input, read_options const& options = {},
         std::pmr::memory_resource* upstream = std::pmr::get_default_resource()) const
        -> std::expected<doc_view, read_error> {
        auto raw = [&] {
            if constexpr (bqd::detail::owned_view_input<Input>) {
                std::remove_cvref_t<Input> const owned(std::move(input));
                return detail::decode_frames(bq::detail::byte_span(owned), options);
            } else {
                return detail::decode_frames(bq::detail::byte_span(input), options);
            }
        }();
        if (!raw) {
            return std::unexpected(raw.error());
        }
        auto view = bq::bqd.view(std::move(*raw), detail::bqd_options(options), upstream);
        if (!view) {
            return std::unexpected(detail::raw_failure(view.error()));
        }
        return std::move(*view);
    }
};

} // namespace bq::format::bqz
