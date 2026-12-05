#pragma once

#include <bq/detail/binary.hpp>
#include <bq/doc_view.hpp>
#include <bq/format/bqd/detail/parser.hpp>
#include <bq/format/bqd/detail/sink.hpp>
#include <bq/format/bqd/detail/tree_builder.hpp>
#include <bq/format/bqd/detail/view_builder.hpp>
#include <bq/format/bqd/detail/writer.hpp>
#include <bq/format/bqd/error.hpp>
#include <bq/format/bqd/options.hpp>
#include <bq/format/bytes_io.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory_resource>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bq::format::bqd {

struct backend {
    static constexpr std::string_view name = "bqd";
    static constexpr std::array<std::string_view, 2> extensions{"bqd", "bqdoc"};
    using read_options = bqd::read_options;
    using write_options = bqd::write_options;
    using read_error = bqd::read_error;
    using write_error = bqd::write_error;
    using read_errc = bqd::read_errc;
    using write_errc = bqd::write_errc;
    using profiles = format::profiles<profile::native_t>;
    using input = format::bytes_input;
    using output = detail::output;

    template <class Profile, class Tree, class I>
    static auto read(I&& input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        if constexpr (std::ranges::contiguous_range<I> && std::ranges::sized_range<I>) {
            return read_bytes(bq::detail::byte_span(input), options, std::move(root));
        } else {
            std::vector<std::byte> bytes;
            for (auto&& element : input) {
                bytes.push_back(static_cast<std::byte>(element));
            }
            return read_bytes(bytes, options, std::move(root));
        }
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!std::has_single_bit(options.max_alignment) ||
            options.max_alignment > detail::max_alignment) {
            return std::unexpected(write_error{{write_errc::invalid_value, 0}});
        }
        if constexpr (detail::reservable_sink<Sink>) {
            detail::counting_sink counter;
            detail::writer<detail::counting_sink>(counter, options).root(tree);
            sink.reserve(counter.written());
        }
        if (!detail::writer<Sink>(sink, options).root(tree)) {
            return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
        }
        return {};
    }

private:
    template <class Tree>
    static auto read_bytes(std::span<std::byte const> input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        detail::tree_builder<Tree> builder(root);
        if (auto parsed = detail::parse(input, options, builder); !parsed) {
            return std::unexpected(std::move(parsed).error());
        }
        return root;
    }
};

namespace detail {

template <class T>
concept view_byte =
    std::same_as<T, std::byte> || std::same_as<T, char> || std::same_as<T, unsigned char>;

template <class Input>
concept borrowed_view_input =
    std::ranges::contiguous_range<Input> && std::ranges::sized_range<Input> &&
    std::ranges::borrowed_range<Input> &&
    view_byte<std::remove_const_t<std::ranges::range_value_t<Input>>>;

template <class Input>
concept owned_view_input = !std::is_lvalue_reference_v<Input> &&
                           (std::same_as<std::remove_cvref_t<Input>, mapped_file> ||
                            std::same_as<std::remove_cvref_t<Input>, std::vector<std::byte>> ||
                            std::same_as<std::remove_cvref_t<Input>, std::string> ||
                            std::same_as<std::remove_cvref_t<Input>, flexarray<std::byte>>);

} // namespace detail

class frontend : public format::frontend<backend> {
public:
    template <class Input>
        requires detail::owned_view_input<Input> || detail::borrowed_view_input<Input>
    [[nodiscard]] auto
    view(Input&& input, read_options const& options = {},
         std::pmr::memory_resource* upstream = std::pmr::get_default_resource()) const
        -> std::expected<doc_view, read_error> {
        if constexpr (detail::owned_view_input<Input>) {
            if (std::ranges::empty(input)) {
                return doc_view();
            }
            auto block = bq::detail::view::make_state(
                upstream, bq::detail::view::byte_holder(std::move(input)));
            block->bytes = std::visit(
                []<class Holder>(Holder const& held) -> std::span<std::byte const> {
                    if constexpr (std::same_as<Holder, std::monostate>) {
                        return {};
                    } else {
                        return bq::detail::byte_span(held);
                    }
                },
                block->owned);
            return build(std::move(block), options, upstream);
        } else {
            auto const bytes = bq::detail::byte_span(input);
            if (bytes.empty()) {
                return doc_view();
            }
            auto block = bq::detail::view::make_state(upstream, {});
            block->bytes = bytes;
            return build(std::move(block), options, upstream);
        }
    }

private:
    static auto build(bq::detail::view::state_ptr block, read_options const& options,
                      std::pmr::memory_resource* upstream) -> std::expected<doc_view, read_error> {
        auto const root = [&]() -> std::expected<doc_view_node, read_error> {
            detail::view_builder builder(block->arena, upstream);
            if (auto parsed = detail::parse(block->bytes, options, builder); !parsed) {
                return std::unexpected(std::move(parsed).error());
            }
            return builder.root();
        }();
        if (!root) {
            return std::unexpected(root.error());
        }
        return bq::detail::view::doc_view_access::make(std::move(block), *root);
    }
};

} // namespace bq::format::bqd
