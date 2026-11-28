#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>
#include <bq/format/detail/native_form.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace bq::detail::format::binary {

// ADR 0018: a Payload up to 4 KiB that passes the text check is a text string.
inline constexpr std::size_t max_text_payload_size = 4096;

// ADR 0012: `$b64:` + the standard base64 of the Key bytes, for Formats without byte-string keys.
inline std::string_view binary_key_text(std::string_view key, std::string& buffer) {
    constexpr auto prefix = markers::binary_key;
    buffer.assign(prefix);
    buffer.resize(prefix.size() + base_encoded_size<base64>(key.size()));
    (void)base_encode<base64>(std::as_bytes(std::span(key)),
                              std::span(buffer).subspan(prefix.size()));
    return buffer;
}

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
        if (native::payload_decision(payload, is_text, max_text_payload_size) ==
            native::payload_kind::bytes) {
            return emitter_.bytes(payload);
        }
        return emitter_.text(payload);
    }

    Emitter& emitter_;
    std::string key_text_;
};

} // namespace bq::detail::format::binary
