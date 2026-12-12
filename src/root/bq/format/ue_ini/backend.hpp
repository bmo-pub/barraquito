#pragma once

#include <bq/format/detail/limits.hpp>
#include <bq/format/frontend.hpp>
#include <bq/format/profile.hpp>
#include <bq/format/ue_ini/detail/emitter.hpp>
#include <bq/format/ue_ini/detail/input.hpp>
#include <bq/format/ue_ini/detail/lines.hpp>
#include <bq/format/ue_ini/detail/quoted.hpp>
#include <bq/format/ue_ini/error.hpp>
#include <bq/format/ue_ini/options.hpp>

#include <array>
#include <expected>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace bq::format::ue_ini::detail {

template <class Tree>
auto read(std::string_view input, ue_ini::read_options const& options, Tree root)
    -> std::expected<Tree, ue_ini::read_error> {
    format::detail::entry_limit entries(options.max_entries);
    std::unordered_map<std::string, Tree*> sections;
    Tree* section = nullptr;
    decoded_input const source(input);
    line_splitter lines(source.text());
    logical_line line;
    auto const too_many_entries = [&] {
        return std::unexpected(ue_ini::read_error{
            {ue_ini::read_errc::entry_limit, source.input_offset(line.offset)}, line.line, 1});
    };
    while (lines.next(line)) {
        auto const classified = classify(line.text);
        if (classified.kind == line_kind::header) {
            auto folded = ascii_folded(classified.section_name);
            if (auto const found = sections.find(folded); found != sections.end()) {
                section = found->second;
                continue;
            }
            if (!entries.count()) {
                return too_many_entries();
            }
            section = &root.children().emplace_back(classified.section_name).second;
            sections.emplace(std::move(folded), section);
        } else if (classified.kind == line_kind::entry && section != nullptr) {
            if (!entries.count()) {
                return too_many_entries();
            }
            auto& entry = section->children().emplace_back(classified.key).second;
            if (classified.value.starts_with('"')) {
                auto const decoded = decode_quoted(classified.value);
                entry.payload().assign_range(std::as_bytes(std::span(decoded)));
            } else {
                entry.payload().assign_range(std::as_bytes(std::span(classified.value)));
            }
        }
    }
    return root;
}

} // namespace bq::format::ue_ini::detail

namespace bq::format::ue_ini {

struct backend {
    static constexpr std::string_view name = "ue_ini";
    static constexpr std::array<std::string_view, 1> extensions{"ini"};
    using read_options = ue_ini::read_options;
    using write_options = ue_ini::write_options;
    using read_error = ue_ini::read_error;
    using write_error = ue_ini::write_error;
    using read_errc = ue_ini::read_errc;
    using write_errc = ue_ini::write_errc;
    using profiles = format::profiles<profile::interop_t>;
    using input = format::text_input;
    using output = format::text_output;

    template <class Profile, class Tree>
    static auto read(std::string_view input, read_options const& options, Tree root)
        -> std::expected<Tree, read_error> {
        return detail::read(input, options, std::move(root));
    }

    template <class Profile, class Tree, class Sink>
    static auto write(Tree const& tree, Sink& sink, write_options const& options)
        -> std::expected<void, write_error> {
        detail::emitter emitter(sink, options.line_ending);
        if (!emitter.write(tree)) {
            return std::unexpected(
                write_error{{emitter.error(), sink.written()}, emitter.failed_tree()});
        }
        return {};
    }
};

} // namespace bq::format::ue_ini
