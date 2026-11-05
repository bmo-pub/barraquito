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
        : root_(std::move(root)), max_entries_(max_entries), pending_(value_target{&root_}) {}

    bool begin_mapping() { return begin_container(); }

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
        pending_ = value_target{&child, role};
        return true;
    }

    bool end_mapping() {
        auto& mapping = frames_.back();
        if (fit_binary(mapping)) {
            return end_container(value_kind::payload);
        }
        if (mapping.role != marker::envelope || !fit_envelope(mapping)) {
            fit_payload(mapping);
        }
        return end_container(value_kind::other);
    }

    bool begin_sequence() { return begin_container(); }

    bool end_sequence() { return end_container(value_kind::other); }

    bool scalar(token_kind kind, std::string_view text) {
        auto const target = next_value_target();
        if (!target) {
            return false;
        }
        if (kind != token_kind::null) {
            target->tree->payload().assign_range(std::as_bytes(std::span(text)));
        }
        record_value(target->role,
                     kind == token_kind::string ? value_kind::string : value_kind::other);
        return true;
    }

    bool bytes(std::span<std::byte const> data) {
        auto const target = next_value_target();
        if (!target) {
            return false;
        }
        target->tree->payload().assign_range(data);
        record_value(target->role, value_kind::payload);
        return true;
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    enum class marker { none, payload, binary, envelope, envelope_key, envelope_tree };
    enum class value_kind { string, payload, other };

    struct candidate {
        std::size_t count = 0;
        std::size_t index = 0;
        value_kind value = value_kind::other;

        bool fits_once() const noexcept { return count == 1 && value != value_kind::other; }
    };

    struct value_target {
        Tree* tree;
        marker role = marker::none;
    };

    struct frame {
        Tree* tree;
        marker role;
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

    std::optional<value_target> next_value_target() {
        if (pending_) {
            return std::exchange(pending_, std::nullopt);
        }
        if (!count_entry()) {
            return std::nullopt;
        }
        auto& [key, child] = frames_.back().tree->children().emplace_back(std::string_view());
        return value_target{&child};
    }

    bool begin_container() {
        auto const target = next_value_target();
        if (!target) {
            return false;
        }
        frames_.push_back({target->tree, target->role});
        return true;
    }

    void record_value(marker role, value_kind value) {
        if (role != marker::none) {
            frames_.back().candidate_for(role).value = value;
        }
    }

    bool end_container(value_kind value) {
        auto const role = frames_.back().role;
        frames_.pop_back();
        record_value(role, value);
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
    std::optional<value_target> pending_;
    std::vector<frame> frames_;
};

} // namespace bq::detail::object_format
