#pragma once

#include <bq/detail/sink.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/json/detail/native_writer.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/yaml/detail/emitter.hpp>
#include <bq/format/yaml/detail/handler.hpp>
#include <bq/format/yaml/detail/interop_builder.hpp>
#include <bq/format/yaml/detail/interop_writer.hpp>
#include <bq/format/yaml/detail/native_builder.hpp>
#include <bq/format/yaml/error.hpp>
#include <bq/format/yaml/options.hpp>

#include <ryml_all.hpp>

#include <algorithm>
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

inline yaml::read_errc read_errc_of(handler_errc errc) noexcept {
    using yaml::read_errc;
    switch (errc) {
    case handler_errc::syntax:
        return read_errc::syntax;
    case handler_errc::depth_limit:
        return read_errc::depth_limit;
    case handler_errc::entry_limit:
        return read_errc::entry_limit;
    case handler_errc::multiple_documents:
        return read_errc::multiple_documents;
    case handler_errc::unsupported_key:
        return read_errc::unsupported_key;
    case handler_errc::unknown_anchor:
        return read_errc::unknown_anchor;
    case handler_errc::recursive_alias:
        return read_errc::recursive_alias;
    case handler_errc::invalid_merge:
        return read_errc::invalid_merge;
    }
    return read_errc::syntax;
}

enum class binary_reading { raw, filtered };

// rapidyaml has no options setter; the engine's own `m_options` is not const, so this is defined.
template <class Engine>
c4::yml::ParserOptions& mutable_options(Engine& parser) noexcept {
    return const_cast<c4::yml::ParserOptions&>(parser.options());
}

template <class Profile, class Tree>
auto parse(std::string_view input, std::size_t skipped, yaml::read_options const& options,
           Tree& root, binary_reading binary) -> std::optional<yaml::read_error> {
    using yaml::read_errc;
    using builder_type =
        format::detail::by_profile<Profile, native_builder<Tree>, interop_builder<Tree>>;
    std::string buffer(input.substr(skipped));
    auto const like = using_allocator_of(root);
    builder_type builder(std::move(root), options.max_entries);
    handler<builder_type, Profile> events(builder, options.max_depth, like);
    c4::yml::ParseEngine<handler<builder_type, Profile>> parser(&events);
    if (binary == binary_reading::raw) {
        events.read_raw_binary(mutable_options(parser));
    }
    try {
        parser.parse_in_place_ev("", c4::substr(buffer.data(), buffer.size()));
    } catch (handler_failure const& failure) {
        auto const at = failure.offset == unknown_offset ? events.offset() : failure.offset;
        auto errc = read_errc_of(failure.errc);
        if (errc == read_errc::syntax && at >= buffer.size()) {
            errc = read_errc::unexpected_end;
        }
        return error_at(input, errc, skipped + at);
    } catch (raw_binary_failure const&) {
        root = std::move(builder).result();
        root.children().clear();
        root.payload().clear();
        return parse<Profile>(input, skipped, options, root, binary_reading::filtered);
    }
    root = std::move(builder).result();
    return std::nullopt;
}

} // namespace bq::format::yaml::detail

namespace bq::format::yaml {

struct backend {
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
        return root;
    }

    template <class Profile, class Tree, class R>
    static auto write(Tree const& tree, R&& out, write_options const&)
        -> std::expected<std::ranges::borrowed_iterator_t<R>, write_error> {
        auto sink = bq::detail::make_sink(std::ranges::begin(out), std::ranges::end(out));
        detail::emitter emitter(sink);
        if constexpr (std::same_as<Profile, profile::native_t>) {
            if (!format::json::detail::native_writer(emitter).write(tree)) {
                return std::unexpected(write_error{{write_errc::sink_full, sink.written()}});
            }
        } else {
            detail::interop_writer writer(emitter);
            if (!writer.write(tree)) {
                return std::unexpected(
                    write_error{{writer.error(), sink.written()}, writer.failed_tree()});
            }
        }
        return std::move(sink).finish();
    }
};

} // namespace bq::format::yaml
