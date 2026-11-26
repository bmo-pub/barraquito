#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <string_view>

namespace bq::detail::format::binary {

// ADR 0018: a Payload up to 4 KiB that passes the text check is a text string.
inline constexpr std::size_t max_text_payload_size = 4096;

template <class Emitter>
class native_writer {
public:
    explicit native_writer(Emitter& emitter) : emitter_(emitter) {}

    template <document Tree>
    bool write(Tree const& tree) {
        auto const elements = native::native_form(tree);
        auto const counts = native::element_counts_of(elements, tree.children().size());
        switch (elements.kind) {
        case native::form::payload:
            return payload_value(payload_text(tree.payload()));
        case native::form::sequence:
            return emitter_.begin_array(counts.container_count) && values(tree);
        case native::form::mapping:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   members(tree);
        case native::form::items:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   key_member(elements) && emitter_.text(markers::items) &&
                   emitter_.begin_array(counts.marker_array_count) && values(tree);
        case native::form::pairs:
            return emitter_.begin_map(counts.container_count) && payload_member(tree, elements) &&
                   emitter_.text(markers::pairs) &&
                   emitter_.begin_array(counts.marker_array_count) && pairs(tree);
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
            if (!emitter_.begin_map(1) || !name(key) || !write(child)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool payload_member(Tree const& tree, native::form_elements const& elements) {
        return !elements.payload_member ||
               (emitter_.text(markers::payload) && payload_value(payload_text(tree.payload())));
    }

    bool key_member(native::form_elements const& elements) {
        return !elements.key_member || (emitter_.text(markers::key) && key_value(elements.key));
    }

    bool key_value(std::string_view key) {
        return is_text(key) ? emitter_.text(key) : emitter_.bytes(key);
    }

    bool name(std::string_view key) {
        switch (native::spell_key(key, is_text)) {
        case native::key_spelling::binary:
            return emitter_.bytes(key);
        case native::key_spelling::escaped:
            return emitter_.prefixed_text(markers::prefix, key);
        case native::key_spelling::text:
            break;
        }
        return emitter_.text(key);
    }

    bool payload_value(std::string_view payload) {
        if (native::payload_decision(payload, is_text, max_text_payload_size) ==
            native::payload_kind::bytes) {
            return emitter_.bytes(payload);
        }
        return emitter_.text(payload);
    }

    Emitter& emitter_;
};

} // namespace bq::detail::format::binary
