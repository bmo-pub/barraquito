#pragma once

#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/detail/binary/native_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace bq::format::bson::detail {

// One traversal; `Output` is an `element_sink` of either pass.
template <class Output>
class native_writer {
public:
    native_writer(Output& out, std::size_t text_limit)
        : out_(out), text_limit_(format::detail::no_limit_if_zero(text_limit)) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& tree) {
        auto const elements = format::detail::native::native_form(tree);
        if (!out_.begin_document()) {
            return false;
        }
        switch (elements.kind) {
        case format::detail::native::form::payload:
            if (!tree.payload().empty() &&
                !payload_element(format::detail::markers::payload, tree)) {
                return false;
            }
            break;
        case format::detail::native::form::sequence:
            if (!out_.element(element_type::array, {}, format::detail::markers::items) ||
                !array(tree)) {
                return false;
            }
            break;
        default:
            if (!body(tree, elements)) {
                return false;
            }
        }
        return closed(tree);
    }

    // Only the measure pass fails here: a document, string or binary size above `max_size`.
    bq::format::bson::write_errc failure() const noexcept {
        return bq::format::bson::write_errc::invalid_value;
    }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    template <class Tree>
    bool body(Tree const& tree, format::detail::native::form_elements const& elements) {
        if (elements.payload_member && !payload_element(format::detail::markers::payload, tree)) {
            return false;
        }
        switch (elements.kind) {
        case format::detail::native::form::items:
            return (!elements.key_member ||
                    payload_value(elements.key, tree,
                                  [&](element_type type) {
                                      return out_.element(type, {}, format::detail::markers::key);
                                  })) &&
                   out_.element(element_type::array, {}, format::detail::markers::items) &&
                   array(tree);
        case format::detail::native::form::pairs:
            return out_.element(element_type::array, {}, format::detail::markers::pairs) &&
                   pairs(tree);
        default:
            for (auto const& [key, child] : tree.children()) {
                if (!named_member(key, child)) {
                    return false;
                }
            }
            return true;
        }
    }

    template <class Tree>
    bool array(Tree const& tree) {
        if (!out_.begin_document()) {
            return false;
        }
        std::size_t index = 0;
        for (auto const& [key, child] : tree.children()) {
            if (!member(index++, child)) {
                return false;
            }
        }
        return closed(tree);
    }

    template <class Tree>
    bool pairs(Tree const& tree) {
        if (!out_.begin_document()) {
            return false;
        }
        std::size_t index = 0;
        for (auto const& [key, child] : tree.children()) {
            if (!out_.element(element_type::document, index++) || !out_.begin_document() ||
                !named_member(key, child) || !closed(child)) {
                return false;
            }
        }
        return closed(tree);
    }

    template <class Tree>
    bool named_member(std::string_view key, Tree const& child) {
        switch (format::detail::native::spell_key(key, format::detail::is_text)) {
        case format::detail::native::key_spelling::binary:
            return member({}, format::detail::binary::binary_key_text(key, key_text_), child);
        case format::detail::native::key_spelling::escaped:
            return member(std::string_view(&format::detail::markers::prefix, 1), key, child);
        case format::detail::native::key_spelling::text:
            break;
        }
        return member({}, key, child);
    }

    template <class Tree>
    bool member(std::size_t index, Tree const& child) {
        return value(child, [&](element_type type) { return out_.element(type, index); });
    }

    template <class Tree>
    bool member(std::string_view prefix, std::string_view key, Tree const& child) {
        return value(child, [&](element_type type) { return out_.element(type, prefix, key); });
    }

    template <class Tree, class Element>
    bool value(Tree const& child, Element const& element) {
        auto const elements = format::detail::native::native_form(child);
        switch (elements.kind) {
        case format::detail::native::form::payload:
            return payload_value(format::detail::payload_text(child.payload()), child, element);
        case format::detail::native::form::sequence:
            return element(element_type::array) && array(child);
        default:
            return element(element_type::document) && out_.begin_document() &&
                   body(child, elements) && closed(child);
        }
    }

    template <class Tree>
    bool payload_element(std::string_view marker, Tree const& tree) {
        return payload_value(format::detail::payload_text(tree.payload()), tree,
                             [&](element_type type) { return out_.element(type, {}, marker); });
    }

    template <class Tree, class Element>
    bool payload_value(std::string_view payload, Tree const& tree, Element const& element) {
        if (format::detail::native::payload_decision(payload, format::detail::is_text,
                                                     text_limit_) ==
            format::detail::native::payload_kind::bytes) {
            return element(element_type::binary) && sized(out_.binary(0, payload), tree);
        }
        return element(element_type::string) && sized(out_.string(payload), tree);
    }

    template <class Tree>
    bool closed(Tree const& tree) {
        return sized(out_.end_document(), tree);
    }

    template <class Tree>
    bool sized(bool ok, Tree const& tree) noexcept {
        if (!ok) {
            failed_tree_ = &tree;
        }
        return ok;
    }

    Output& out_;
    std::size_t text_limit_;
    std::string key_text_;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::format::bson::detail
