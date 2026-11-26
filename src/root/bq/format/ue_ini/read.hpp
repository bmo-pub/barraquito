#pragma once

#include <bq/doc.hpp>
#include <bq/format/detail/array_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/ue_ini/detail/input.hpp>
#include <bq/format/ue_ini/detail/lines.hpp>
#include <bq/format/ue_ini/detail/quoted.hpp>
#include <bq/format/ue_ini/error.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>

namespace bq::ue_ini {

struct read_options {
    std::size_t max_entries = 0;
};

} // namespace bq::ue_ini

namespace bq::detail::ue_ini {

template <class Tree>
auto read(std::string_view input, bq::ue_ini::read_options const& options, Tree root)
    -> std::expected<Tree, bq::ue_ini::read_error> {
    bq::detail::format::entry_limit entries(options.max_entries);
    std::unordered_map<std::string, Tree*> sections;
    Tree* section = nullptr;
    decoded_input const source(input);
    line_splitter lines(source.text());
    logical_line line;
    auto const too_many_entries = [&] {
        return std::unexpected(bq::ue_ini::read_error{
            {bq::ue_ini::read_errc::entry_limit, source.input_offset(line.offset)}, line.line, 1});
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

template <class I>
concept text_input = std::ranges::contiguous_range<I> && std::ranges::sized_range<I> &&
                     std::same_as<std::ranges::range_value_t<I>, char>;

template <text_input I>
std::string_view text_of(I const& input) noexcept {
    if constexpr (std::is_bounded_array_v<I>) {
        return bq::detail::format::array_text(input);
    } else {
        return {std::ranges::data(input), std::ranges::size(input)};
    }
}

} // namespace bq::detail::ue_ini

namespace bq::ue_ini {

template <class Tree = bq::doc, bq::detail::ue_ini::text_input I>
    requires bq::detail::format::document<Tree>
auto read(I const& input, read_options const& options = {}) -> std::expected<Tree, read_error> {
    return bq::detail::ue_ini::read(bq::detail::ue_ini::text_of(input), options, Tree());
}

template <class Tree = bq::doc, bq::detail::ue_ini::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, read_options const& options, Allocator const& allocator)
    -> std::expected<Tree, read_error> {
    return bq::detail::ue_ini::read(bq::detail::ue_ini::text_of(input), options, Tree(allocator));
}

template <class Tree = bq::doc, bq::detail::ue_ini::text_input I, class Allocator>
    requires bq::detail::format::document<Tree> && std::uses_allocator_v<Tree, Allocator>
auto read(I const& input, Allocator const& allocator) -> std::expected<Tree, read_error> {
    return bq::detail::ue_ini::read(bq::detail::ue_ini::text_of(input), {}, Tree(allocator));
}

} // namespace bq::ue_ini
