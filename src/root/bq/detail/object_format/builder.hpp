#pragma once

#include <bq/base_encoding.hpp>
#include <bq/detail/object_format/events.hpp>
#include <bq/detail/object_format/markers.hpp>

#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::detail::object_format {

template <document Tree>
class builder {
public:
    builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), max_entries_(max_entries) {
        frames_.push_back({&root_});
    }

    bool begin_mapping() { return begin_value(frame_kind::mapping); }

    bool member_name(std::string_view name) {
        if (!count_entry()) {
            return false;
        }
        auto& parent = frames_.back();
        auto const role = marker_role(name, parent.role == marker::envelope);
        if (role != marker::none) {
            auto& found = parent.candidate_for(role);
            found.index = parent.tree->children().size();
            ++found.count;
        } else if (name.starts_with(markers::prefix) &&
                   name.substr(1).starts_with(markers::prefix)) {
            name.remove_prefix(1);
        }
        auto& [key, child] = parent.tree->children().emplace_back(name);
        frames_.push_back({&child});
        frames_.back().role = role;
        return true;
    }

    bool end_mapping() {
        auto& mapping = frames_.back();
        if (fit_binary(mapping)) {
            return end_value(value_kind::payload);
        }
        if (mapping.role != marker::envelope || !fit_envelope(mapping)) {
            fit_payload(mapping);
        }
        return end_value(value_kind::other);
    }

    bool begin_sequence() { return begin_value(frame_kind::sequence); }

    bool end_sequence() { return end_value(value_kind::other); }

    bool scalar(token_kind kind, std::string_view text) {
        auto* const slot = value_slot();
        if (slot == nullptr) {
            return false;
        }
        if (kind != token_kind::null) {
            slot->tree->payload().assign_range(std::as_bytes(std::span(text)));
        }
        return end_value(kind == token_kind::string ? value_kind::string : value_kind::other);
    }

    bool bytes(std::span<std::byte const> data) {
        auto* const slot = value_slot();
        if (slot == nullptr) {
            return false;
        }
        slot->tree->payload().assign_range(data);
        return end_value(value_kind::payload);
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    enum class frame_kind { slot, mapping, sequence };
    enum class marker { none, payload, binary, envelope, envelope_key, envelope_tree };
    enum class value_kind { string, payload, other };

    struct candidate {
        std::size_t count = 0;
        std::size_t index = 0;
        value_kind value = value_kind::other;

        bool fits_once() const noexcept { return count == 1 && value != value_kind::other; }
    };

    struct frame {
        Tree* tree;
        frame_kind kind = frame_kind::slot;
        marker role = marker::none;
        std::array<candidate, 5> candidates{};

        candidate& candidate_for(marker which) {
            return candidates[static_cast<std::size_t>(which) - 1];
        }

        auto child(std::size_t index) { return std::next(tree->children().begin(), index); }
    };

    static marker marker_role(std::string_view name, bool in_envelope) {
        if (name == markers::payload) {
            return marker::payload;
        }
        if (name == markers::binary) {
            return marker::binary;
        }
        if (name == markers::envelope) {
            return marker::envelope;
        }
        if (in_envelope && name == markers::envelope_key) {
            return marker::envelope_key;
        }
        if (in_envelope && name == markers::envelope_tree) {
            return marker::envelope_tree;
        }
        return marker::none;
    }

    bool count_entry() {
        if (max_entries_ != 0 && entries_ == max_entries_) {
            return false;
        }
        ++entries_;
        return true;
    }

    frame* value_slot() {
        auto& top = frames_.back();
        if (top.kind != frame_kind::sequence) {
            return &top;
        }
        if (!count_entry()) {
            return nullptr;
        }
        auto& [key, child] = top.tree->children().emplace_back(std::string_view());
        return &frames_.emplace_back(&child);
    }

    bool begin_value(frame_kind kind) {
        auto* const slot = value_slot();
        if (slot == nullptr) {
            return false;
        }
        slot->kind = kind;
        return true;
    }

    bool end_value(value_kind value) {
        auto const role = frames_.back().role;
        frames_.pop_back();
        if (role != marker::none) {
            frames_.back().candidate_for(role).value = value;
        }
        return true;
    }

    static bool fit_binary(frame& mapping) {
        auto const& found = mapping.candidate_for(marker::binary);
        if (found.count != 1 || found.value != value_kind::string ||
            mapping.tree->children().size() != 1) {
            return false;
        }
        auto const encoded = payload_text(mapping.child(found.index)->second.payload());
        auto const size = base_decoded_size<base64>(encoded);
        if (!size) {
            return false;
        }
        auto& payload = mapping.tree->payload();
        payload.resize(*size);
        (void)base_decode<base64>(encoded, std::span(payload.data(), payload.size()));
        mapping.tree->children().clear();
        return true;
    }

    static void fit_payload(frame& mapping) {
        auto const& found = mapping.candidate_for(marker::payload);
        if (!found.fits_once()) {
            return;
        }
        auto const member = mapping.child(found.index);
        mapping.tree->payload() = std::move(member->second.payload());
        mapping.tree->children().erase(member);
    }

    bool fit_envelope(frame& envelope) {
        auto const& key_member = envelope.candidate_for(marker::envelope_key);
        auto const& tree_member = envelope.candidate_for(marker::envelope_tree);
        if (!key_member.fits_once() || tree_member.count > 1 ||
            envelope.tree->children().size() != 1 + tree_member.count) {
            return false;
        }
        auto key_bytes = std::move(envelope.child(key_member.index)->second.payload());
        auto content =
            tree_member.count == 1
                ? std::optional<Tree>(std::move(envelope.child(tree_member.index)->second))
                : std::nullopt;
        auto& children = std::prev(frames_.end(), 2)->tree->children();
        children.pop_back();
        auto& [key, entry] = children.emplace_back(payload_text(key_bytes));
        if (content) {
            entry = std::move(*content);
        }
        return true;
    }

    Tree root_;
    std::size_t max_entries_;
    std::size_t entries_ = 1;
    std::vector<frame> frames_;
};

} // namespace bq::detail::object_format
