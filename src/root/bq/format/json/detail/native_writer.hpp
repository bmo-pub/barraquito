// Also YAML's Native writer.
#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/flow.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace bq::format::json::detail {

template <class Emitter>
class native_writer {
public:
    explicit native_writer(Emitter& emitter) : emitter_(emitter) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& tree) {
        auto const elements = format::detail::native::native_form(tree);
        switch (elements.kind) {
        case format::detail::native::form::payload:
            return payload_value(format::detail::payload_text(tree.payload()));
        case format::detail::native::form::sequence:
            return sequence(tree);
        case format::detail::native::form::mapping:
            return mapping(tree, elements);
        case format::detail::native::form::items:
            return items(tree, elements);
        case format::detail::native::form::pairs:
            return pairs(tree, elements);
        }
        return false;
    }

private:
    template <class Tree>
    bool sequence(Tree const& tree) {
        auto const written_size = [this](std::string_view text) -> std::optional<std::size_t> {
            if (format::detail::native::payload_decision(text, format::detail::is_text,
                                                         emitter_.text_limit()) ==
                format::detail::native::payload_kind::bytes) {
                return std::nullopt;
            }
            return emitter_.flow_element_size(text);
        };
        auto const& element_text = format::detail::native_flow_text;
        if (format::detail::fits_flow(emitter_, tree.children(), element_text, written_size)) {
            return emitter_.flow_sequence(
                format::detail::flow_texts(tree.children(), element_text));
        }
        return block_sequence(tree);
    }

    template <class Tree>
    bool block_sequence(Tree const& tree) {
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
    bool mapping(Tree const& tree, format::detail::native::form_elements const& elements) {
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
    bool items(Tree const& tree, format::detail::native::form_elements const& elements) {
        if (!emitter_.begin_mapping() || !payload_member(tree, elements)) {
            return false;
        }
        if (elements.key_member &&
            (!emitter_.member_name(format::detail::markers::key) || !payload_value(elements.key))) {
            return false;
        }
        return emitter_.member_name(format::detail::markers::items) && block_sequence(tree) &&
               emitter_.end_mapping();
    }

    template <class Tree>
    bool pairs(Tree const& tree, format::detail::native::form_elements const& elements) {
        if (!emitter_.begin_mapping() || !payload_member(tree, elements) ||
            !emitter_.member_name(format::detail::markers::pairs) || !emitter_.begin_sequence()) {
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
    bool payload_member(Tree const& tree, format::detail::native::form_elements const& elements) {
        return !elements.payload_member ||
               (emitter_.member_name(format::detail::markers::payload) &&
                payload_value(format::detail::payload_text(tree.payload())));
    }

    template <class Tree>
    bool member(std::string_view key, Tree const& child) {
        return name(key) && write(child);
    }

    bool name(std::string_view key) {
        switch (format::detail::native::spell_key(key, format::detail::is_text)) {
        case format::detail::native::key_spelling::binary:
            return emitter_.binary_name(std::as_bytes(std::span(key)));
        case format::detail::native::key_spelling::escaped:
            return emitter_.member_name(format::detail::native::escaped_key(key));
        case format::detail::native::key_spelling::text:
            break;
        }
        return emitter_.member_name(key);
    }

    bool payload_value(std::string_view payload) {
        if (format::detail::native::payload_decision(payload, format::detail::is_text,
                                                     emitter_.text_limit()) ==
            format::detail::native::payload_kind::bytes) {
            return emitter_.bytes(std::as_bytes(std::span(payload)));
        }
        return emitter_.scalar(payload);
    }

    Emitter& emitter_;
};

} // namespace bq::format::json::detail
