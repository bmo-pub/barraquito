#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>
#include <bq/format/xml/detail/names.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/detail/tree.hpp>
#include <bq/format/xml/error.hpp>
#include <bq/format/xml/options.hpp>

#include <algorithm>
#include <cstddef>
#include <ranges>
#include <string_view>
#include <unordered_set>

namespace bq::format::xml::detail {

// Keys and Payloads are XML syntax; each is checked and written verbatim.
template <class Emitter>
class interop_writer {
public:
    interop_writer(Emitter& emitter, bq::format::xml::write_options const& options) noexcept
        : emitter_(emitter), ascii_(options.ascii) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& root) {
        if (!root.payload().empty()) {
            return fail(root);
        }
        bool element_seen = false;
        bool doctype_seen = false;
        bool first = true;
        for (auto const& [key, child] : root.children()) {
            if (!format::detail::is_utf8(key)) {
                return fail(child, bq::format::xml::write_errc::invalid_text);
            }
            if (!check_ascii(key, child)) {
                return false;
            }
            if (key == names::declaration) {
                if (!first || !is_leaf(child)) {
                    return fail(child);
                }
                if (!check(child, check_declaration(payload_of(child))) || !emitter_.line(0) ||
                    !emitter_.put("<?xml ") || !emitter_.put(payload_of(child)) ||
                    !emitter_.put("?>")) {
                    return false;
                }
            } else if (key == names::doctype) {
                if (doctype_seen || element_seen || !is_leaf(child)) {
                    return fail(child);
                }
                doctype_seen = true;
                if (!check_ascii(payload_of(child), child)) {
                    return false;
                }
                if (!emitter_.line(0) || !emitter_.put("<!DOCTYPE") ||
                    !emitter_.put(payload_of(child)) || !emitter_.put(">")) {
                    return false;
                }
            } else if (key == names::text) {
                if (is_leaf(child) && !format::detail::is_utf8(payload_of(child))) {
                    return fail(child, bq::format::xml::write_errc::invalid_text);
                }
                if (!is_leaf(child) || !is_whitespace_only(payload_of(child))) {
                    return fail(child);
                }
                if (!emitter_.line(0) || !emitter_.put(payload_of(child))) {
                    return false;
                }
            } else if (is_markup(key)) {
                if (!check_markup(key, child) || !emitter_.line(0) || !markup(key, child)) {
                    return false;
                }
            } else if (is_name(key) && !element_seen) {
                element_seen = true;
                if (!emitter_.line(0) || !element(key, child, 0, emitter_.indents())) {
                    return false;
                }
            } else {
                return fail(child);
            }
            first = false;
        }
        return element_seen || fail(root);
    }

    bq::format::xml::write_errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_; }

private:
    template <class Tree>
    bool fail(Tree const& tree,
              bq::format::xml::write_errc code = bq::format::xml::write_errc::invalid_value) {
        error_ = code;
        failed_ = &tree;
        return false;
    }

    static bool is_markup(std::string_view key) noexcept {
        return key == names::comment || key.starts_with(names::processing_instruction_prefix);
    }

    template <class Tree>
    bool check_markup(std::string_view key, Tree const& tree) {
        if (!is_leaf(tree)) {
            return fail(tree);
        }
        auto const payload = payload_of(tree);
        return check(tree, key == names::comment
                               ? check_comment(payload)
                               : check_processing_instruction(key.substr(1), payload)) &&
               check_ascii(key, tree) && check_ascii(payload, tree);
    }

    template <class Tree>
    bool markup(std::string_view key, Tree const& tree) {
        auto const payload = payload_of(tree);
        if (key == names::comment) {
            return emitter_.put("<!--") && emitter_.put(payload) && emitter_.put("-->");
        }
        return emitter_.put("<") && emitter_.put(key) &&
               (payload.empty() || (emitter_.put(" ") && emitter_.put(payload))) &&
               emitter_.put("?>");
    }

    template <class Tree>
    bool check(Tree const& tree, raw_check result) {
        switch (result) {
        case raw_check::ill_formed:
            return fail(tree, bq::format::xml::write_errc::invalid_text);
        case raw_check::invalid:
            return fail(tree);
        default:
            return true;
        }
    }

    template <class Tree>
    bool check_name(std::string_view name, Tree const& tree) {
        if (!format::detail::is_utf8(name)) {
            return fail(tree, bq::format::xml::write_errc::invalid_text);
        }
        return (is_name(name) || fail(tree)) && check_ascii(name, tree);
    }

    // With `ascii`, Interop has no escape: references in raw text would read back as a
    // different Payload.
    template <class Tree>
    bool check_ascii(std::string_view text, Tree const& tree) {
        return !ascii_ || format::detail::is_ascii(text) || fail(tree);
    }

    template <class Tree>
    bool check_attributes(Tree const& attribute_entry) {
        if (!attribute_entry.payload().empty()) {
            return fail(attribute_entry);
        }
        std::unordered_set<std::string_view> seen;
        for (auto const& [name, attribute] : attribute_entry.children()) {
            if (!check_name(name, attribute)) {
                return false;
            }
            if (!is_leaf(attribute) || !seen.insert(name).second) {
                return fail(attribute);
            }
            auto const value = payload_of(attribute);
            if (!check(attribute, check_raw_attribute_value(value)) ||
                !check_ascii(value, attribute)) {
                return false;
            }
            if (value.contains('"') && value.contains('\'')) {
                return fail(attribute);
            }
        }
        return true;
    }

    // The children after `@`: elements, `#` text pieces, comments and PIs.
    template <class Tree>
    bool check_content(Tree const& tree, auto first) {
        for (auto child = first; child != std::ranges::end(tree.children()); ++child) {
            auto const& [key, child_tree] = *child;
            if (key == names::text) {
                if (!is_leaf(child_tree)) {
                    return fail(child_tree);
                }
                if (!check(child_tree, check_raw_text(payload_of(child_tree))) ||
                    !check_ascii(payload_of(child_tree), child_tree)) {
                    return false;
                }
            } else if (is_markup(key)) {
                if (!check_markup(key, child_tree)) {
                    return false;
                }
            } else if (!check_name(key, child_tree)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool element(std::string_view name, Tree const& tree, std::size_t depth, bool layout) {
        auto child = std::ranges::begin(tree.children());
        auto const end = std::ranges::end(tree.children());
        Tree const* attributes = nullptr;
        if (child != end && child->first == names::attributes) {
            attributes = &child->second;
            if (!check_attributes(*attributes)) {
                return false;
            }
            ++child;
        }
        auto const payload = payload_of(tree);
        bool const leaf = child == end;
        if (!leaf && !payload.empty()) {
            return fail(tree);
        }
        if (!check_content(tree, child) ||
            (leaf && (!check(tree, check_raw_text(payload)) || !check_ascii(payload, tree)))) {
            return false;
        }
        if (!emitter_.start_tag(name)) {
            return false;
        }
        if (attributes != nullptr) {
            for (auto const& [attribute_name, attribute] : attributes->children()) {
                auto const value = payload_of(attribute);
                if (!emitter_.raw_attribute(attribute_name, value,
                                            value.contains('"') ? '\'' : '"')) {
                    return false;
                }
            }
        }
        if (leaf) {
            if (payload.empty()) {
                return emitter_.end_empty_element();
            }
            return emitter_.end_start_tag() && emitter_.put(payload) && emitter_.end_tag(name);
        }
        bool const child_layout = layout && std::ranges::none_of(child, end, [](auto const& entry) {
                                      return entry.first == names::text;
                                  });
        if (!emitter_.end_start_tag()) {
            return false;
        }
        for (; child != end; ++child) {
            auto const& [key, child_tree] = *child;
            if (child_layout && !emitter_.line(depth + 1)) {
                return false;
            }
            bool const written = key == names::text ? emitter_.put(payload_of(child_tree))
                                 : is_markup(key)
                                     ? markup(key, child_tree)
                                     : element(key, child_tree, depth + 1, child_layout);
            if (!written) {
                return false;
            }
        }
        return (!child_layout || emitter_.line(depth)) && emitter_.end_tag(name);
    }

    Emitter& emitter_;
    bool ascii_;
    bq::format::xml::write_errc error_ = bq::format::xml::write_errc::sink_full;
    void const* failed_ = nullptr;
};

} // namespace bq::format::xml::detail
