#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/xml/detail/handler.hpp>
#include <bq/format/xml/detail/names.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/error.hpp>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::xml::detail {

// Standard base64 with padding and XML whitespace skipped, or nothing when it is not valid.
inline std::optional<std::vector<std::byte>> decode_base64(std::string_view text) {
    auto const significant = std::ranges::count_if(text, [](char c) { return !is_xml_space(c); });
    if (significant % 4 != 0) {
        return std::nullopt;
    }
    auto const size = bq::base_decoded_size<bq::base64>(text);
    if (!size) {
        return std::nullopt;
    }
    std::vector<std::byte> bytes(*size);
    if (!bq::base_decode<bq::base64>(text, bytes)) {
        return std::nullopt;
    }
    return bytes;
}

template <format::detail::document Tree>
class native_builder {
public:
    template <class Options>
    native_builder(Tree root, Options const& options)
        : root_(std::move(root)), state_(root_, options.max_depth, options.max_entries) {}

    bool start_element(char const* name_text, char const** attribute_pairs) {
        std::string_view const name = name_text;
        expat_attributes const attributes(attribute_pairs);
        bool const is_root_element = state_.in_document_root();
        bool const is_first_child = !state_.top().has_child_elements;
        if (!state_.enter() || !flush_piece_before_child()) {
            return false;
        }
        if (is_root_element) {
            markers_ = declares_markers(attributes);
        }
        if (markers_ && name == names::root && is_root_element) {
            state_.push(root_);
            marker_frames_.emplace_back();
            return add_attributes(root_, attributes, is_root_element);
        }
        if (markers_ && name == names::payload && is_first_child && !state_.in_document_root() &&
            state_.top().tree->payload().empty() && only_encoding(attributes)) {
            auto& candidate = add_child(*state_.top().tree, name);
            state_.push(candidate);
            marker_frames_.push_back(
                {.payload_candidate = true, .encoding_at = {}, .attributes_counted = false});
            return add_attributes(candidate, attributes, false);
        }
        std::string_view key = name;
        std::string decoded_key;
        char const* key_attribute = nullptr;
        if (markers_ && name == names::key) {
            key_attribute = fitting_key(attributes, key, decoded_key);
        }
        if (!state_.count()) {
            return false;
        }
        auto& element = add_child(*state_.top().tree, key);
        state_.push(element);
        marker_frames_.emplace_back();
        return add_attributes(element, attributes, is_root_element, key_attribute);
    }

    bool end_element(char const*) {
        auto& frame = state_.top();
        auto& marker = marker_frames_.back();
        if (frame.has_child_elements) {
            if (!add_piece(frame)) {
                return false;
            }
        } else if (!assign_text(frame, marker)) {
            return false;
        }
        state_.clear_text();
        bool const payload_candidate = marker.payload_candidate;
        marker_frames_.pop_back();
        state_.pop();
        return !payload_candidate || resolve_payload_candidate();
    }

    bool character_data(std::string_view text) {
        state_.append_text(text);
        return true;
    }

    bool external_entity_reference() {
        return state_.fail(bq::format::xml::read_errc::unsupported_entity);
    }

    bool skipped_entity() { return state_.fail(bq::format::xml::read_errc::unsupported_entity); }

    bq::format::xml::read_errc failure() const noexcept { return state_.failure(); }

    Tree result() && { return std::move(root_); }

private:
    struct marker_frame {
        bool payload_candidate = false;
        std::optional<std::size_t> encoding_at;
        bool attributes_counted = false;
    };

    static bool declares_markers(expat_attributes attributes) noexcept {
        for (auto const [name, value] : attributes) {
            if (name == names::marker_declaration) {
                return value == names::marker_namespace;
            }
        }
        return false;
    }

    static bool only_encoding(expat_attributes attributes) noexcept {
        for (auto const attribute : attributes) {
            if (attribute.name != names::encoding) {
                return false;
            }
        }
        return true;
    }

    // The name of the one `bq:name` or `bq:name64` XML attribute that gives `<bq:key>` its Key.
    static char const* fitting_key(expat_attributes attributes, std::string_view& key,
                                   std::string& decoded) {
        std::optional<expat_attribute> found;
        for (auto const attribute : attributes) {
            if (attribute.name == names::key_name || attribute.name == names::key_name64) {
                if (found) {
                    return nullptr;
                }
                found = attribute;
            }
        }
        if (!found) {
            return nullptr;
        }
        if (found->name == names::key_name) {
            key = found->value;
            return found->name.data();
        }
        auto const bytes = decode_base64(found->value);
        if (!bytes) {
            return nullptr;
        }
        decoded.assign(reinterpret_cast<char const*>(bytes->data()), bytes->size());
        key = decoded;
        return found->name.data();
    }

    bool flush_piece_before_child() {
        auto& frame = state_.top();
        if (!state_.in_document_root()) {
            if (!add_piece(frame) || !encoding_is_data(marker_frames_.back()) ||
                !payload_candidate_is_data(marker_frames_.back())) {
                return false;
            }
        }
        frame.has_child_elements = true;
        state_.clear_text();
        return true;
    }

    bool add_piece(element_frame<Tree>& frame) {
        auto const text = state_.text();
        if (is_whitespace_only(text)) {
            return true;
        }
        if (!state_.count()) {
            return false;
        }
        assign(add_child(*frame.tree, names::text), text);
        return true;
    }

    bool add_attributes(Tree& element, expat_attributes attributes, bool is_root_element,
                        char const* key_attribute = nullptr) {
        auto& marker = marker_frames_.back();
        Tree* attribute_entry = nullptr;
        bool attribute_entry_counted = false;
        std::size_t index = 0;
        for (auto const [name, value] : attributes) {
            if (name.data() == key_attribute ||
                (markers_ && is_root_element && name == names::marker_declaration)) {
                continue;
            }
            bool const encoding =
                markers_ && name == names::encoding && value == names::base64_encoding;
            if (!encoding && !attribute_entry_counted) {
                if (!state_.count()) {
                    return false;
                }
                attribute_entry_counted = true;
            }
            if (!encoding && !state_.count()) {
                return false;
            }
            if (attribute_entry == nullptr) {
                attribute_entry = &add_child(element, names::attributes);
            }
            if (encoding) {
                marker.encoding_at = index;
            }
            assign(add_child(*attribute_entry, name), value);
            ++index;
        }
        marker.attributes_counted = attribute_entry_counted;
        return true;
    }

    // A `bq:enc="b64"` that turns out to be data is counted, with its `@` if not yet counted.
    bool encoding_is_data(marker_frame& marker) {
        if (!marker.encoding_at) {
            return true;
        }
        marker.encoding_at.reset();
        if (!marker.attributes_counted && !state_.count()) {
            return false;
        }
        return state_.count();
    }

    bool payload_candidate_is_data(marker_frame& marker) {
        if (!marker.payload_candidate) {
            return true;
        }
        marker.payload_candidate = false;
        return state_.count();
    }

    bool assign_text(element_frame<Tree>& frame, marker_frame& marker) {
        auto const text = state_.text();
        if (marker.encoding_at) {
            if (auto const bytes = decode_base64(text)) {
                erase_encoding(*frame.tree, *marker.encoding_at);
                marker.encoding_at.reset();
                assign(*frame.tree, *bytes);
                return true;
            }
            if (!encoding_is_data(marker)) {
                return false;
            }
        }
        assign(*frame.tree, text);
        return true;
    }

    static void erase_encoding(Tree& element, std::size_t index) {
        auto& children = element.children();
        auto& attributes = std::ranges::begin(children)->second.children();
        attributes.erase(
            std::next(std::ranges::begin(attributes), static_cast<std::ptrdiff_t>(index)));
        if (std::ranges::empty(attributes)) {
            children.erase(std::ranges::begin(children));
        }
    }

    // A `<bq:payload>` that kept no child elements and no XML attributes is its parent's Payload.
    bool resolve_payload_candidate() {
        auto& parent = *state_.top().tree;
        auto& children = parent.children();
        auto const candidate = std::prev(std::ranges::end(children));
        if (!std::ranges::empty(candidate->second.children())) {
            return state_.count();
        }
        parent.payload() = std::move(candidate->second.payload());
        children.erase(candidate);
        return true;
    }

    Tree root_;
    handler_state<Tree> state_;
    std::vector<marker_frame> marker_frames_;
    bool markers_ = false;
};

} // namespace bq::format::xml::detail
