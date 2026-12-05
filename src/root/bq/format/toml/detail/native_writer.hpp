#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/toml/detail/emitter.hpp>
#include <bq/format/toml/detail/layout.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bq::format::toml::detail {

template <class Emitter>
class native_writer {
public:
    explicit native_writer(Emitter& emitter) : emitter_(emitter) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        auto const elements = format::detail::native::native_form(root);
        std::vector<member<Tree>> members;
        if (elements.kind == format::detail::native::form::payload) {
            if (!root.payload().empty()) {
                members.push_back(text_member<Tree>(format::detail::markers::payload,
                                                    format::detail::payload_text(root.payload())));
            }
        } else if (elements.kind == format::detail::native::form::sequence) {
            members.push_back({format::detail::markers::items, member_kind::items, {}, &root});
        } else {
            members = members_of(root, elements);
        }
        std::vector<member<Tree>> path;
        return table_body(members, path);
    }

private:
    enum class member_kind { text, child, items, pairs };

    // A text member is a Marker with `text`; the others hold `tree`.
    template <class Tree>
    struct member {
        std::string_view name;
        member_kind kind;
        std::string_view text;
        Tree const* tree;

        bool is_marker() const noexcept { return kind != member_kind::child; }
    };

    template <class Tree>
    static member<Tree> text_member(std::string_view name, std::string_view text) {
        return {name, member_kind::text, text, nullptr};
    }

    template <class Tree>
    static bool is_table_form(Tree const& tree) {
        auto const kind = format::detail::native::native_form(tree).kind;
        return kind != format::detail::native::form::payload &&
               kind != format::detail::native::form::sequence;
    }

    template <class Tree>
    static bool is_table_array(member<Tree> const& item) {
        bool const sequence = item.kind == member_kind::items ||
                              (item.kind == member_kind::child &&
                               format::detail::native::native_form(*item.tree).kind ==
                                   format::detail::native::form::sequence);
        return sequence && std::ranges::all_of(item.tree->children(), [](auto const& element) {
                   return is_table_form(element.second);
               });
    }

    template <class Tree>
    static bool is_section(member<Tree> const& item) {
        return (item.kind == member_kind::child && is_table_form(*item.tree)) ||
               is_table_array(item);
    }

    template <class Tree>
    static std::size_t section_run_start(std::vector<member<Tree>> const& members) {
        return detail::section_run_start(members,
                                         [](auto const& item) { return is_section(item); });
    }

    template <class Tree>
    static std::optional<std::size_t> element_size(Tree const& element) {
        if (format::detail::native::native_form(element).kind !=
            format::detail::native::form::payload) {
            return std::nullopt;
        }
        auto const payload = format::detail::payload_text(element.payload());
        if (format::detail::native::payload_decision(payload, format::detail::is_text,
                                                     max_text_size) ==
                format::detail::native::payload_kind::bytes ||
            payload.contains('\n')) {
            return std::nullopt;
        }
        return quotes_size + payload.size();
    }

    template <class Tree>
    static std::vector<member<Tree>>
    members_of(Tree const& tree, format::detail::native::form_elements const& elements) {
        std::vector<member<Tree>> members;
        if (elements.payload_member) {
            members.push_back(text_member<Tree>(format::detail::markers::payload,
                                                format::detail::payload_text(tree.payload())));
        }
        switch (elements.kind) {
        case format::detail::native::form::items:
            if (elements.key_member) {
                members.push_back(text_member<Tree>(format::detail::markers::key, elements.key));
            }
            members.push_back({format::detail::markers::items, member_kind::items, {}, &tree});
            break;
        case format::detail::native::form::pairs:
            members.push_back({format::detail::markers::pairs, member_kind::pairs, {}, &tree});
            break;
        default:
            for (auto const& [key, child] : tree.children()) {
                members.push_back({key, member_kind::child, {}, &child});
            }
            break;
        }
        return members;
    }

    template <class Tree>
    static std::vector<member<Tree>> members_of(Tree const& tree) {
        return members_of(tree, format::detail::native::native_form(tree));
    }

    template <class Tree>
    bool table_body(std::vector<member<Tree>> const& members, std::vector<member<Tree>>& path) {
        auto const sections = section_run_start(members);
        if (sections != 0 && !path.empty() && !header(path, header_kind::table)) {
            return false;
        }
        return table_members(members, sections, path);
    }

    template <class Tree>
    bool table_members(std::vector<member<Tree>> const& members, std::size_t sections,
                       std::vector<member<Tree>>& path) {
        for (std::size_t i = 0; i < sections; ++i) {
            if (!name(members[i]) || !emitter_.put(key_separator) || !value(members[i]) ||
                !emitter_.put('\n')) {
                return false;
            }
        }
        for (std::size_t i = sections; i < members.size(); ++i) {
            path.push_back(members[i]);
            bool const written = is_table_array(members[i])
                                     ? array_sections(*members[i].tree, path)
                                     : table_body(members_of(*members[i].tree), path);
            if (!written) {
                return false;
            }
            path.pop_back();
        }
        return true;
    }

    template <class Tree>
    bool array_sections(Tree const& array, std::vector<member<Tree>>& path) {
        for (auto const& [key, element] : array.children()) {
            auto const members = members_of(element);
            if (!header(path, header_kind::array_of_tables) ||
                !table_members(members, section_run_start(members), path)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool header(std::vector<member<Tree>> const& path, header_kind kind) {
        return emitter_.header(path, kind,
                               [this](member<Tree> const& segment) { return name(segment); });
    }

    template <class Tree>
    bool name(member<Tree> const& item) {
        return item.is_marker() ? emitter_.name(item.name) : key(item.name);
    }

    bool key(std::string_view key) {
        switch (format::detail::native::spell_key(key, format::detail::is_text)) {
        case format::detail::native::key_spelling::binary:
            return emitter_.binary_name(std::as_bytes(std::span(key)));
        case format::detail::native::key_spelling::escaped:
            escaped_key_.assign(1, format::detail::markers::prefix).append(key);
            return emitter_.name(escaped_key_);
        case format::detail::native::key_spelling::text:
            break;
        }
        return emitter_.name(key);
    }

    static std::size_t line_prefix_size(std::string_view key) noexcept {
        return key.size() + key_separator.size();
    }

    template <class Tree>
    bool value(member<Tree> const& item) {
        switch (item.kind) {
        case member_kind::text:
            return payload_value(item.text);
        case member_kind::child:
            return tree_value(*item.tree, line_prefix_size(item.name));
        case member_kind::items:
            return sequence(*item.tree, line_prefix_size(item.name));
        case member_kind::pairs:
            return emitter_.array(
                item.tree->children(), false, [&](auto const& key, Tree const& child) {
                    return emitter_.put("{ ") && this->key(key) && emitter_.put(key_separator) &&
                           tree_value(child, line_prefix_size(key)) && emitter_.put(" }");
                });
        }
        return false;
    }

    template <class Tree>
    bool tree_value(Tree const& tree, std::size_t prefix_size) {
        auto const elements = format::detail::native::native_form(tree);
        switch (elements.kind) {
        case format::detail::native::form::payload:
            return payload_value(format::detail::payload_text(tree.payload()));
        case format::detail::native::form::sequence:
            return sequence(tree, prefix_size);
        default:
            break;
        }
        auto const members = members_of(tree, elements);
        if (!emitter_.put('{')) {
            return false;
        }
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (!emitter_.put(i == 0 ? " " : element_separator) || !name(members[i]) ||
                !emitter_.put(key_separator) || !value(members[i])) {
                return false;
            }
        }
        return emitter_.put(" }");
    }

    template <class Tree>
    bool sequence(Tree const& tree, std::size_t prefix_size) {
        bool const one_line = is_one_line_array(
            tree, prefix_size, [](Tree const& element) { return element_size(element); });
        return emitter_.array(tree.children(), one_line,
                              [&](auto const&, Tree const& child) { return tree_value(child, 0); });
    }

    bool payload_value(std::string_view payload) {
        switch (format::detail::native::payload_decision(payload, format::detail::is_text,
                                                         max_text_size)) {
        case format::detail::native::payload_kind::empty:
            return emitter_.put(R"("")");
        case format::detail::native::payload_kind::bytes:
            return emitter_.binary(std::as_bytes(std::span(payload)));
        case format::detail::native::payload_kind::text:
            break;
        }
        return emitter_.string(payload);
    }

    Emitter& emitter_;
    std::string escaped_key_;
};

} // namespace bq::format::toml::detail
