#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/format/json/detail/token_kind.hpp>

#include <cstddef>
#include <span>
#include <string_view>

namespace bq::detail::json {

template <class Emitter>
class native_writer {
public:
    explicit native_writer(Emitter& emitter) : emitter_(emitter) {}

    template <format::document Tree>
    bool write(Tree const& tree) {
        auto const elements = format::native::native_form(tree);
        switch (elements.kind) {
        case format::native::form::payload:
            return payload_value(format::payload_text(tree.payload()));
        case format::native::form::sequence:
            return sequence(tree);
        case format::native::form::mapping:
            return mapping(tree, elements);
        case format::native::form::items:
            return items(tree, elements);
        case format::native::form::pairs:
            return pairs(tree, elements);
        }
        return false;
    }

private:
    template <class Tree>
    bool sequence(Tree const& tree) {
        if (!emitter_.begin_sequence()) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!write(child)) {
                return false;
            }
        }
        return emitter_.end_sequence();
    }

    template <class Tree>
    bool mapping(Tree const& tree, format::native::form_elements const& elements) {
        if (!emitter_.begin_mapping() || !payload_member(tree, elements)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!member(key, child)) {
                return false;
            }
        }
        return emitter_.end_mapping();
    }

    template <class Tree>
    bool items(Tree const& tree, format::native::form_elements const& elements) {
        if (!emitter_.begin_mapping() || !payload_member(tree, elements)) {
            return false;
        }
        if (elements.key_member &&
            (!emitter_.member_name(format::markers::key) || !payload_value(elements.key))) {
            return false;
        }
        return emitter_.member_name(format::markers::items) && sequence(tree) &&
               emitter_.end_mapping();
    }

    template <class Tree>
    bool pairs(Tree const& tree, format::native::form_elements const& elements) {
        if (!emitter_.begin_mapping() || !payload_member(tree, elements) ||
            !emitter_.member_name(format::markers::pairs) || !emitter_.begin_sequence()) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!emitter_.begin_mapping() || !member(key, child) || !emitter_.end_mapping()) {
                return false;
            }
        }
        return emitter_.end_sequence() && emitter_.end_mapping();
    }

    template <class Tree>
    bool payload_member(Tree const& tree, format::native::form_elements const& elements) {
        return !elements.payload_member || (emitter_.member_name(format::markers::payload) &&
                                            payload_value(format::payload_text(tree.payload())));
    }

    template <class Tree>
    bool member(std::string_view key, Tree const& child) {
        return name(key) && write(child);
    }

    bool name(std::string_view key) {
        switch (format::native::spell_key(key, is_text)) {
        case format::native::key_spelling::binary:
            return emitter_.binary_name(std::as_bytes(std::span(key)));
        case format::native::key_spelling::escaped:
            return emitter_.member_name(format::native::escaped_key(key));
        case format::native::key_spelling::text:
            break;
        }
        return emitter_.member_name(key);
    }

    bool payload_value(std::string_view payload) {
        if (format::native::payload_decision(payload, is_text, max_text_size) ==
            format::native::payload_kind::bytes) {
            return emitter_.bytes(std::as_bytes(std::span(payload)));
        }
        return emitter_.scalar(token_kind::string, payload);
    }

    Emitter& emitter_;
};

} // namespace bq::detail::json
