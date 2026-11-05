#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/events.hpp>
#include <bq/format/detail/markers.hpp>

#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string>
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
        if (decode_binary_key(name)) {
            auto& [key, child] = parent.tree->children().emplace_back(std::string_view(binary_key_));
            pending_ = value_target{&child};
            return true;
        }
        auto const role = marker_role(name);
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
        if (fit_items(mapping) || fit_pairs(mapping)) {
            return end_container(value_kind::other);
        }
        bool const fitted = fit_payload(mapping);
        return end_container(!fitted && mapping.tree->children().size() == 1
                                 ? value_kind::single_member
                                 : value_kind::other);
    }

    bool begin_sequence() { return begin_container(); }

    bool end_sequence() {
        return end_container(frames_.back().only_single_members
                                 ? value_kind::sequence_of_single_members
                                 : value_kind::sequence);
    }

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
    enum class marker { none, payload, binary, key, items, pairs };
    enum class value_kind {
        string,
        payload,
        single_member,
        sequence,
        sequence_of_single_members,
        other
    };

    struct candidate {
        std::size_t count = 0;
        std::size_t index = 0;
        value_kind value = value_kind::other;

        bool is_payload_value() const noexcept {
            return value == value_kind::string || value == value_kind::payload;
        }

        bool fits_once() const noexcept { return count == 1 && is_payload_value(); }

        bool fits_at_most_once() const noexcept { return count == 0 || fits_once(); }

        bool is_sequence() const noexcept {
            return value == value_kind::sequence ||
                   value == value_kind::sequence_of_single_members;
        }
    };

    struct value_target {
        Tree* tree;
        marker role = marker::none;
    };

    struct frame {
        Tree* tree;
        marker role;
        std::array<candidate, 5> candidates{};
        bool only_single_members = true;

        candidate& candidate_for(marker which) {
            return candidates[static_cast<std::size_t>(which) - 1];
        }

        auto child(std::size_t index) { return std::next(tree->children().begin(), index); }
    };

    static marker marker_role(std::string_view name) {
        if (name == markers::payload) {
            return marker::payload;
        }
        if (name == markers::binary) {
            return marker::binary;
        }
        if (name == markers::key) {
            return marker::key;
        }
        if (name == markers::items) {
            return marker::items;
        }
        if (name == markers::pairs) {
            return marker::pairs;
        }
        return marker::none;
    }

    bool decode_binary_key(std::string_view name) {
        if (!name.starts_with(markers::binary_key) || name.size() == markers::binary_key.size()) {
            return false;
        }
        auto const encoded = name.substr(markers::binary_key.size());
        auto const size = base_decoded_size<base64>(encoded);
        if (!size) {
            return false;
        }
        binary_key_.resize(*size);
        (void)base_decode<base64>(encoded, std::as_writable_bytes(std::span(binary_key_)));
        return true;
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
        if (frames_.empty()) {
            return;
        }
        auto& parent = frames_.back();
        parent.only_single_members =
            parent.only_single_members && value == value_kind::single_member;
        if (role != marker::none) {
            parent.candidate_for(role).value = value;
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

    static bool fit_items(frame& mapping) {
        auto const& items = mapping.candidate_for(marker::items);
        auto const& key = mapping.candidate_for(marker::key);
        auto const& payload = mapping.candidate_for(marker::payload);
        if (items.count != 1 || !items.is_sequence() || !key.fits_at_most_once() ||
            !payload.fits_at_most_once() ||
            mapping.tree->children().size() != 1 + key.count + payload.count) {
            return false;
        }
        auto const key_bytes = key.count == 1
                                   ? std::move(mapping.child(key.index)->second.payload())
                                   : typename Tree::payload_type();
        replace_children(mapping, items.index, [&](auto& item) {
            return std::pair<std::string_view, Tree&>(payload_text(key_bytes), item);
        });
        return true;
    }

    static bool fit_pairs(frame& mapping) {
        auto const& pairs = mapping.candidate_for(marker::pairs);
        auto const& payload = mapping.candidate_for(marker::payload);
        if (pairs.count != 1 || pairs.value != value_kind::sequence_of_single_members ||
            !payload.fits_at_most_once() ||
            mapping.tree->children().size() != 1 + payload.count) {
            return false;
        }
        replace_children(mapping, pairs.index, [](auto& pair) {
            auto& [key, tree] = *pair.children().begin();
            return std::pair<std::string_view, Tree&>(key, tree);
        });
        return true;
    }

    template <class EntryOf>
    static void replace_children(frame& mapping, std::size_t marker_index, EntryOf entry_of) {
        auto const& payload = mapping.candidate_for(marker::payload);
        if (payload.count == 1) {
            mapping.tree->payload() = std::move(mapping.child(payload.index)->second.payload());
        }
        auto entries = std::move(mapping.child(marker_index)->second.children());
        auto& children = mapping.tree->children();
        children.clear();
        for (auto& [ignored, value] : entries) {
            auto const [key, tree] = entry_of(value);
            children.emplace_back(key).second = std::move(tree);
        }
    }

    static bool fit_payload(frame& mapping) {
        auto const& found = mapping.candidate_for(marker::payload);
        if (!found.fits_once()) {
            return false;
        }
        auto const member = mapping.child(found.index);
        mapping.tree->payload() = std::move(member->second.payload());
        mapping.tree->children().erase(member);
        return true;
    }

    Tree root_;
    std::size_t max_entries_;
    std::size_t entries_ = 1;
    std::optional<value_target> pending_;
    std::vector<frame> frames_;
    std::string binary_key_;
};

} // namespace bq::detail::object_format
