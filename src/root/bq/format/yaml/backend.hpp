#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/json/detail/native_writer.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml/dereference.hpp>
#include <bq/format/yaml/detail/emitter.hpp>
#include <bq/format/yaml/detail/events.hpp>
#include <bq/format/yaml/detail/interop_builder.hpp>
#include <bq/format/yaml/detail/interop_writer.hpp>
#include <bq/format/yaml/detail/native_builder.hpp>
#include <bq/format/yaml/error.hpp>
#include <bq/format/yaml/options.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <expected>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

namespace bq::format::yaml::detail {

inline bool starts_with_wide_bom(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\x00\x00\xFE\xFF"sv);
}

inline yaml::read_error error_at(std::string_view input, yaml::read_errc errc,
                                 std::size_t offset) noexcept {
    offset = std::min(offset, input.size());
    std::string_view const before = input.substr(0, offset);
    auto const last_line_feed = before.rfind('\n');
    return {{errc, offset},
            1 + static_cast<std::size_t>(std::ranges::count(before, '\n')),
            last_line_feed == std::string_view::npos ? offset + 1 : offset - last_line_feed};
}

template <class Profile, class Tree>
auto parse(std::string_view input, std::size_t skipped, yaml::read_options const& options,
           Tree& root, binary_reading binary) -> std::optional<yaml::read_error> {
    using builder_type =
        format::detail::by_profile<Profile, native_builder<Tree>, interop_builder<Tree>>;
    auto const like = using_allocator_of(root);
    builder_type builder(std::move(root), options.max_entries);
    builder_events<builder_type, Profile> handler(builder, options.max_depth, like);
    auto const result = detail::parse(input.substr(skipped), options.max_depth, binary, handler);
    root = std::move(builder).result();
    switch (result.outcome) {
    case parse_result::status::done:
        return std::nullopt;
    case parse_result::status::failed:
        return error_at(input, result.failure.errc, skipped + result.failure.offset);
    case parse_result::status::raw_binary_rejected:
        root.children().clear();
        root.payload().clear();
        return parse<Profile>(input, skipped, options, root, binary_reading::filtered);
    }
    return std::nullopt;
}

} // namespace bq::format::yaml::detail

namespace bq::format::yaml {

struct backend {
    static constexpr std::string_view name = "yaml";
    static constexpr std::array<std::string_view, 2> extensions{"yaml", "yml"};
    using read_options = yaml::read_options;
    using write_options = yaml::write_options;
    using read_error = yaml::read_error;
    using write_error = yaml::write_error;
    using read_errc = yaml::read_errc;
    using write_errc = yaml::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::text_input;
    using output = format::text_output;

    template <class Profile, class Tree>
    static auto read(std::string_view input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        if (detail::starts_with_wide_bom(input)) {
            return std::unexpected(detail::error_at(input, read_errc::unsupported_encoding, 0));
        }
        std::size_t const skipped = input.starts_with(format::detail::utf8_byte_order_mark)
                                        ? format::detail::utf8_byte_order_mark.size()
                                        : 0;
        if (auto const error = detail::parse<Profile>(input, skipped, options, root,
                                                      detail::binary_reading::raw)) {
            return std::unexpected(*error);
        }
        if constexpr (std::same_as<Profile, profile::interop_t> && detail::dereferenceable<Tree>) {
            if (options.dereference) {
                auto dereferenced =
                    yaml::dereference(std::move(root), {.max_depth = options.max_depth,
                                                        .max_entries = options.max_entries});
                if (!dereferenced) {
                    return std::unexpected(read_error{{dereferenced.error().code, 0}});
                }
                return *std::move(dereferenced);
            }
        }
        return root;
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!detail::valid(options)) {
            return std::unexpected(write_error{{write_errc::invalid_option, 0}});
        }
        detail::emitter emitter(sink, options);
        if constexpr (std::same_as<Profile, profile::native_t>) {
            if (!format::json::detail::native_writer(emitter).write(tree)) {
                return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
            }
        } else {
            detail::interop_writer writer(emitter, options.ascii);
            if (!writer.write(tree)) {
                return std::unexpected(
                    write_error{{writer.error(), sink.written()}, writer.failed_tree()});
            }
        }
        return {};
    }
};

} // namespace bq::format::yaml
