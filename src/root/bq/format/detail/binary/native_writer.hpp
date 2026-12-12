#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/native_text.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <string>
#include <string_view>

namespace bq::format::detail::binary {

template <class Emitter>
class native_writer {
public:
    native_writer(Emitter& emitter, std::size_t text_limit)
        : emitter_(emitter), text_limit_(no_limit_if_zero(text_limit)) {}

    template <source_document Tree>
    bool write(Tree const& tree) {
        auto const elements = native::native_form(tree);
        auto const counts = native::element_counts_of(elements, tree.children().size());
        switch (elements.kind) {
        case native::form::payload:
            return payload_value(payload_text(tree.payload()));
        case native::form::sequence:
            return emitter_.begin_array(counts.container_count) && values(tree) &&
                   emitter_.end_array();
        case native::form::mapping:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   members(tree) && emitter_.end_map();
        case native::form::items:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   key_member(elements) && emitter_.key(markers::items) &&
                   emitter_.begin_array(counts.marker_array_count) && values(tree) &&
                   emitter_.end_array() && emitter_.end_map();
        case native::form::pairs:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   emitter_.key(markers::pairs) &&
                   emitter_.begin_array(counts.marker_array_count) && pairs(tree) &&
                   emitter_.end_array() && emitter_.end_map();
        }
        return false;
    }

private:
    template <class Tree>
    bool values(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (!write(child)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool members(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (!name(key) || !write(child)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool pairs(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (!emitter_.begin_map(1) || !name(key) || !write(child) || !emitter_.end_map()) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool payload_member(Tree const& tree, native::form_elements const& elements) {
        return !elements.payload_member ||
               (emitter_.key(markers::payload) && payload_value(payload_text(tree.payload())));
    }

    bool key_member(native::form_elements const& elements) {
        return !elements.key_member || (emitter_.key(markers::key) && key_value(elements.key));
    }

    bool key_value(std::string_view key) {
        if constexpr (text_keys_only<typename Emitter::codec>) {
            return payload_value(key);
        } else {
            return is_text(key) ? emitter_.text(key) : emitter_.bytes(key);
        }
    }

    bool name(std::string_view key) {
        switch (native::spell_key(key, is_text)) {
        case native::key_spelling::binary:
            if constexpr (text_keys_only<typename Emitter::codec>) {
                return emitter_.key(binary_key_text(key, key_text_));
            } else {
                return emitter_.bytes(key);
            }
        case native::key_spelling::escaped:
            return emitter_.prefixed_key(markers::prefix, key);
        case native::key_spelling::text:
            break;
        }
        return emitter_.key(key);
    }

    bool payload_value(std::string_view payload) {
        if (native::payload_decision(payload, is_text, text_limit_) ==
            native::payload_kind::bytes) {
            return emitter_.bytes(payload);
        }
        return emitter_.text(payload);
    }

    Emitter& emitter_;
    std::size_t text_limit_;
    std::string key_text_;
};

} // namespace bq::format::detail::binary
