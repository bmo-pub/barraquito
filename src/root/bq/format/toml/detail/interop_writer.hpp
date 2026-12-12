#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/toml/detail/emitter.hpp>
#include <bq/format/toml/detail/layout.hpp>
#include <bq/format/toml/detail/names.hpp>
#include <bq/format/toml/detail/scalar.hpp>
#include <bq/format/toml/error.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <ranges>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace bq::format::toml::detail {

// Only TOML's own names are written; every token is checked by the scalar lexer.
template <class Emitter>
class interop_writer {
public:
    explicit interop_writer(Emitter& emitter) : emitter_(emitter) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        if (std::ranges::empty(root.children()) && root.payload().empty()) {
            return true;
        }
        if (bq::format::annotation::kind(root) != bq::format::annotation::node_kind::mapping ||
            !root.payload().empty()) {
            return fail(errc::invalid_value, root);
        }
        std::vector<std::string_view> path;
        return table_body(root, path);
    }

    bq::format::toml::write_errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    using errc = bq::format::toml::write_errc;
    using node_kind = bq::format::annotation::node_kind;

    template <class Tree>
    struct member {
        std::string_view name;
        Tree const* tree;
    };

    struct pair_run {
        bool in_inline_table;
        bool first = true;
    };

    template <class Tree>
    static std::optional<format::detail::interop::descriptor> descriptor_of(Tree const& tree) {
        return format::detail::interop::parse_descriptor(
            format::detail::payload_text(tree.payload()));
    }

    template <class Tree>
    static bool has_qualifier(Tree const& tree, std::string_view qualifier) {
        auto const descriptor = descriptor_of(tree);
        return descriptor && descriptor->qualifier == qualifier;
    }

    // A `$bq:[[]]` sequence whose elements are all tables.
    template <class Tree>
    static bool is_table_array(Tree const& tree) {
        return bq::format::annotation::kind(tree) == node_kind::sequence &&
               has_qualifier(tree, names::qualifiers::array_of_tables) &&
               !std::ranges::empty(tree.children()) &&
               std::ranges::all_of(tree.children(), [](auto const& element) {
                   return bq::format::annotation::kind(element.second) == node_kind::mapping;
               });
    }

    // A `$bq:{.}` table with no Child that needs a section.
    template <class Tree>
    static bool is_dotted(Tree const& tree) {
        return bq::format::annotation::kind(tree) == node_kind::mapping &&
               has_qualifier(tree, names::qualifiers::dotted_table) &&
               !std::ranges::empty(tree.children()) &&
               std::ranges::none_of(tree.children(),
                                    [](auto const& child) { return is_section(child.second); });
    }

    // `dotted_tables` changes only tables without a style.
    template <class Tree>
    bool is_dotted_by_option(Tree const& tree) const {
        return emitter_.options().dotted_tables &&
               bq::format::annotation::kind(tree) == node_kind::mapping && tree.payload().empty() &&
               !std::ranges::empty(tree.children());
    }

    // Unmarked and `$bq:{[]}` tables, table arrays, and dotted tables that fall back can be
    // sections.
    template <class Tree>
    static bool is_section(Tree const& tree) {
        switch (bq::format::annotation::kind(tree)) {
        case node_kind::mapping: {
            auto const descriptor = descriptor_of(tree);
            if (!descriptor || descriptor->qualifier == names::qualifiers::header_table) {
                return true;
            }
            return descriptor->qualifier == names::qualifiers::dotted_table && !is_dotted(tree);
        }
        case node_kind::sequence:
            return is_table_array(tree);
        case node_kind::scalar:
            break;
        }
        return false;
    }

    template <class Tree>
    static std::size_t section_run_start(std::vector<member<Tree>> const& members) {
        return detail::section_run_start(members,
                                         [](auto const& item) { return is_section(*item.tree); });
    }

    static constexpr bool is_mapping_qualifier(std::string_view qualifier) noexcept {
        return qualifier == names::qualifiers::inline_table ||
               qualifier == names::qualifiers::dotted_table ||
               qualifier == names::qualifiers::header_table;
    }

    static constexpr bool is_sequence_qualifier(std::string_view qualifier) noexcept {
        return qualifier == names::qualifiers::array ||
               qualifier == names::qualifiers::array_of_tables;
    }

    template <class Tree>
    bool members_of(Tree const& table, std::vector<member<Tree>>& members) {
        auto const payload = format::detail::payload_text(table.payload());
        if (!payload.empty()) {
            auto const descriptor = format::detail::interop::parse_descriptor(payload);
            if (!descriptor || !descriptor->anchor.empty() ||
                !is_mapping_qualifier(descriptor->qualifier)) {
                return fail(errc::invalid_value, table);
            }
        }
        for (auto const& [key, child] : table.children()) {
            if (format::detail::interop::reserved_dollars(key) == 1) {
                return fail(errc::invalid_value, child);
            }
            auto const name = format::detail::interop::unescaped(key);
            if (!format::detail::is_utf8(name)) {
                return fail(errc::invalid_text, child);
            }
            members.push_back({name, &child});
        }
        return no_repeated_key(table);
    }

    template <class Tree>
    bool no_repeated_key(Tree const& table) {
        auto const& children = table.children();
        if constexpr (requires { children.has_duplicate_keys(); }) {
            if (!children.has_duplicate_keys()) {
                return true;
            }
        }
        std::unordered_set<std::string_view> seen;
        for (auto const& [key, child] : children) {
            if (!seen.insert(key).second) {
                return fail(errc::invalid_value, child);
            }
        }
        return true;
    }

    template <class Tree>
    bool elements_of(Tree const& sequence) {
        auto const descriptor = format::detail::interop::parse_descriptor(
            format::detail::payload_text(sequence.payload()));
        if (!descriptor || !descriptor->anchor.empty() ||
            !is_sequence_qualifier(descriptor->qualifier)) {
            return fail(errc::invalid_value, sequence);
        }
        for (auto const& [key, element] : sequence.children()) {
            if (!std::string_view(key).empty()) {
                return fail(errc::invalid_value, element);
            }
        }
        return true;
    }

    template <class Tree>
    bool table_body(Tree const& table, std::vector<std::string_view>& path) {
        std::vector<member<Tree>> members;
        if (!members_of(table, members)) {
            return false;
        }
        auto const sections = section_run_start(members);
        bool const needs_header =
            sections != 0 || has_qualifier(table, names::qualifiers::header_table);
        if (!path.empty() && needs_header && !header(path, header_kind::table)) {
            return false;
        }
        return table_members(members, sections, path);
    }

    template <class Tree>
    bool table_members(std::vector<member<Tree>> const& members, std::size_t sections,
                       std::vector<std::string_view>& path) {
        std::vector<std::string_view> keys;
        pair_run run{false};
        for (std::size_t i = 0; i < sections; ++i) {
            if (!pairs(members[i].name, *members[i].tree, keys, run)) {
                return false;
            }
        }
        for (std::size_t i = sections; i < members.size(); ++i) {
            path.push_back(members[i].name);
            auto const& tree = *members[i].tree;
            if (!(is_table_array(tree) ? array_sections(tree, path) : table_body(tree, path))) {
                return false;
            }
            path.pop_back();
        }
        return true;
    }

    // A dotted table writes one `a.b = …` pair per Child.
    template <class Tree>
    bool pairs(std::string_view name, Tree const& tree, std::vector<std::string_view>& keys,
               pair_run& run) {
        keys.push_back(name);
        bool written = true;
        if (is_dotted(tree) || (!run.in_inline_table && is_dotted_by_option(tree))) {
            std::vector<member<Tree>> members;
            written = members_of(tree, members);
            for (std::size_t i = 0; written && i < members.size(); ++i) {
                written = pairs(members[i].name, *members[i].tree, keys, run);
            }
        } else {
            written = key_value(keys, tree, run);
        }
        keys.pop_back();
        return written;
    }

    template <class Tree>
    bool key_value(std::vector<std::string_view> const& keys, Tree const& tree, pair_run& run) {
        if (run.in_inline_table && !emitter_.put(run.first ? emitter_.inline_table_start()
                                                           : emitter_.element_separator())) {
            return false;
        }
        run.first = false;
        std::size_t prefix_size = emitter_.key_separator().size();
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if ((i != 0 && !emitter_.put('.')) || !emitter_.name(keys[i])) {
                return false;
            }
            prefix_size += (i == 0 ? 0 : 1) + keys[i].size();
        }
        return emitter_.put(emitter_.key_separator()) && value(tree, prefix_size) &&
               (run.in_inline_table || emitter_.put('\n'));
    }

    template <class Tree>
    bool array_sections(Tree const& array, std::vector<std::string_view>& path) {
        if (!elements_of(array)) {
            return false;
        }
        for (auto const& [key, element] : array.children()) {
            std::vector<member<Tree>> members;
            if (!members_of(element, members) || !header(path, header_kind::array_of_tables) ||
                !table_members(members, section_run_start(members), path)) {
                return false;
            }
        }
        return true;
    }

    bool header(std::vector<std::string_view> const& path, header_kind kind) {
        return emitter_.header(path, kind,
                               [this](std::string_view segment) { return emitter_.name(segment); });
    }

    template <class Tree>
    bool value(Tree const& tree, std::size_t prefix_size) {
        auto const info = format::detail::interop::scan_annotations(tree, rejects);
        switch (info.kind) {
        case node_kind::mapping:
            return inline_table(tree);
        case node_kind::sequence:
            return array(tree, prefix_size);
        case node_kind::scalar:
            break;
        }
        return scalar(tree, info);
    }

    template <class Tree>
    bool inline_table(Tree const& tree) {
        std::vector<member<Tree>> members;
        if (!members_of(tree, members)) {
            return false;
        }
        if (members.empty()) {
            return emitter_.put("{}");
        }
        std::vector<std::string_view> keys;
        pair_run run{true};
        for (auto const& item : members) {
            if (!pairs(item.name, *item.tree, keys, run)) {
                return false;
            }
        }
        return emitter_.put(emitter_.inline_table_end());
    }

    // Typed tokens are written without quotes.
    template <class Tree>
    static std::optional<std::size_t> element_size(Tree const& element) {
        if (bq::format::annotation::kind(element) != node_kind::scalar) {
            return std::nullopt;
        }
        auto const payload = format::detail::payload_text(element.payload());
        if (payload.contains('\n')) {
            return std::nullopt;
        }
        bool const quoted = std::ranges::empty(element.children()) ||
                            format::detail::interop::attribute(
                                element, format::detail::interop::type_key) == names::types::string;
        return payload.size() + (quoted ? quotes_size : 0);
    }

    template <class Tree>
    bool array(Tree const& tree, std::size_t prefix_size) {
        if (!elements_of(tree)) {
            return false;
        }
        bool const one_line = is_one_line_array(
            tree, prefix_size, emitter_, [](Tree const& element) { return element_size(element); });
        return emitter_.array(tree.children(), one_line,
                              [&](auto const&, Tree const& element) { return value(element, 0); });
    }

    static constexpr auto rejects = [](format::detail::interop::attribute_kind kind, std::size_t,
                                       auto const& child) {
        return kind != format::detail::interop::attribute_kind::type ||
               !format::detail::interop::valid_attribute(child);
    };

    template <class Tree>
    bool scalar(Tree const& tree, format::detail::interop::annotation_info<Tree> const& info) {
        if (info.rejected != nullptr) {
            return fail(errc::invalid_value, *info.rejected);
        }
        auto const* type_child = info.type;
        if (type_child != nullptr && !format::detail::interop::valid_attribute(*type_child)) {
            return fail(errc::invalid_value, *type_child);
        }
        auto const payload = format::detail::payload_text(tree.payload());
        auto const type =
            type_child ? format::detail::payload_text(type_child->payload()) : std::string_view();
        if (!type.empty() && type != names::types::string) {
            return names::is_typed_name(type) ? token(tree, payload, type)
                                              : fail(errc::invalid_value, *type_child);
        }
        auto const dollars = format::detail::interop::reserved_dollars(payload);
        if (dollars == 1) {
            return fail(errc::invalid_value, tree);
        }
        auto const text = dollars == 0 ? payload : payload.substr(1);
        return format::detail::is_utf8(text) ? emitter_.string(text)
                                             : fail(errc::invalid_text, tree);
    }

    static constexpr bool is_token_of(std::string_view token, std::string_view type) noexcept {
        auto const scanned = scan_scalar(token).type;
        if (!scanned) {
            return false;
        }
        if (type == names::types::date_time) {
            return scanned == scalar_type::offset_date_time ||
                   scanned == scalar_type::local_date_time;
        }
        return names::type_name(*scanned) == type;
    }

    static constexpr std::optional<std::size_t> missing_seconds_at(std::string_view token,
                                                                   std::string_view type) noexcept {
        constexpr std::size_t time_size = 5;
        constexpr std::size_t date_time_size = 16;
        if (type != names::types::time && type != names::types::date_time) {
            return std::nullopt;
        }
        auto const at = type == names::types::time ? time_size : date_time_size;
        if (at < token.size() && token[at] == ':') {
            return std::nullopt;
        }
        return at;
    }

    template <class Tree>
    bool token(Tree const& tree, std::string_view text, std::string_view type) {
        if (!is_token_of(text, type)) {
            return fail(errc::invalid_value, tree);
        }
        auto const at = missing_seconds_at(text, type);
        if (!at) {
            return emitter_.put(text);
        }
        return emitter_.put(text.substr(0, *at)) && emitter_.put(":00") &&
               emitter_.put(text.substr(*at));
    }

    template <class Tree>
    bool fail(errc error, Tree const& tree) noexcept {
        error_ = error;
        failed_tree_ = &tree;
        return false;
    }

    Emitter& emitter_;
    // Every failure stops the write, so an error that `fail` did not set is a full sink.
    errc error_ = errc::sink_full;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::format::toml::detail
