#pragma once

#include <bq/format/detail/base64_lines.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/xml/detail/emitter.hpp>
#include <bq/format/xml/detail/events.hpp>
#include <bq/format/xml/detail/interop_builder.hpp>
#include <bq/format/xml/detail/interop_writer.hpp>
#include <bq/format/xml/detail/native_builder.hpp>
#include <bq/format/xml/detail/native_writer.hpp>
#include <bq/format/xml/error.hpp>
#include <bq/format/xml/options.hpp>

#include <array>
#include <expected>
#include <ranges>
#include <string_view>
#include <utility>

namespace bq::format::xml::detail {

template <class Profile, class Tree>
struct builder_for {
    using type = native_builder<Tree>;
};

template <class Tree>
struct builder_for<profile::interop_t, Tree> {
    using type = interop_builder<Tree>;
};

template <class Profile, class Emitter>
struct writer_for {
    using type = native_writer<Emitter>;
};

template <class Emitter>
struct writer_for<profile::interop_t, Emitter> {
    using type = interop_writer<Emitter>;
};

} // namespace bq::format::xml::detail

namespace bq::format::xml {

struct backend {
    static constexpr std::string_view name = "xml";
    static constexpr std::array<std::string_view, 1> extensions{"xml"};
    using read_options = xml::read_options;
    using write_options = xml::write_options;
    using read_error = xml::read_error;
    using write_error = xml::write_error;
    using read_errc = xml::read_errc;
    using write_errc = xml::write_errc;
    using profiles = format::profiles<profile::native_t, profile::interop_t>;
    using input = format::text_input;
    using output = format::text_output;

    template <class Profile, class Tree>
    static auto read(std::string_view input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        typename detail::builder_for<Profile, Tree>::type builder(std::move(root), options);
        if (auto const failed = detail::parse(input, builder)) {
            return std::unexpected(*failed);
        }
        return std::move(builder).result();
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        if (!format::detail::is_base64_line_width(options.base64_line_width)) {
            return std::unexpected(write_error{{write_errc::invalid_option, 0}});
        }
        detail::emitter emitter(sink, options);
        typename detail::writer_for<Profile, decltype(emitter)>::type writer(emitter, options);
        if (!writer.write(tree) || (options.final_newline && !emitter.line_end())) {
            return std::unexpected(
                write_error{{writer.error(), sink.written()}, writer.failed_tree()});
        }
        return {};
    }
};

} // namespace bq::format::xml
