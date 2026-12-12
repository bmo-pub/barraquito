#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/toml/detail/emitter.hpp>
#include <bq/format/toml/detail/interop_policy.hpp>
#include <bq/format/toml/detail/interop_writer.hpp>
#include <bq/format/toml/detail/native_policy.hpp>
#include <bq/format/toml/detail/native_writer.hpp>
#include <bq/format/toml/detail/parser.hpp>
#include <bq/format/toml/error.hpp>
#include <bq/format/toml/options.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <expected>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq::format::toml::detail {

inline bool starts_with_wide_bom(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\x00\x00\xFE\xFF"sv);
}

inline toml::read_error error_at(std::string_view input, failure const& failed) noexcept {
    auto const offset = std::min(failed.offset, input.size());
    std::string_view const before = input.substr(0, offset);
    auto const last_line_feed = before.rfind('\n');
    return {{failed.errc, offset},
            1 + static_cast<std::size_t>(std::ranges::count(before, '\n')),
            last_line_feed == std::string_view::npos ? offset + 1 : offset - last_line_feed};
}

template <class Profile, class Tree>
auto read(std::string_view input, toml::read_options const& options, Tree root)
    -> std::expected<Tree, toml::read_error> {
    if (starts_with_wide_bom(input)) {
        return std::unexpected(error_at(input, {toml::read_errc::invalid_text, 0}));
    }
    if (auto const invalid = format::detail::first_invalid_utf8(input)) {
        return std::unexpected(error_at(input, {toml::read_errc::invalid_text, *invalid}));
    }
    std::size_t const skipped = input.starts_with(format::detail::utf8_byte_order_mark)
                                    ? format::detail::utf8_byte_order_mark.size()
                                    : 0;
    using policy_type = std::conditional_t<std::same_as<Profile, profile::native_t>,
                                           native_policy<Tree>, interop_policy<Tree>>;
    policy_type policy;
    parser<policy_type, Tree> document_parser(input, skipped, options.max_depth,
                                              options.max_entries, root, policy);
    if (!document_parser.parse()) {
        return std::unexpected(error_at(input, document_parser.first_failure()));
    }
    policy.finish(document_parser.states());
    return root;
}

} // namespace bq::format::toml::detail

namespace bq::format::toml {

struct backend {
    static constexpr std::string_view name = "toml";
    static constexpr std::array<std::string_view, 1> extensions{"toml"};
    using read_options = toml::read_options;
    using write_options = toml::write_options;
    using read_error = toml::read_error;
    using write_error = toml::write_error;
    using read_errc = toml::read_errc;
    using write_errc = toml::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::text_input;
    using output = format::text_output;

    template <class Profile, class Tree>
    static auto read(std::string_view input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        return detail::read<Profile>(input, options, std::move(root));
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!detail::valid(options)) {
            return std::unexpected(write_error{{write_errc::invalid_option, 0}});
        }
        detail::emitter emitter(sink, options);
        if constexpr (std::same_as<Profile, profile::native_t>) {
            if (!detail::native_writer(emitter).write(tree)) {
                return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
            }
        } else {
            detail::interop_writer writer(emitter);
            if (!writer.write(tree)) {
                return std::unexpected(
                    write_error{{writer.error(), sink.written()}, writer.failed_tree()});
            }
        }
        return {};
    }
};

} // namespace bq::format::toml
