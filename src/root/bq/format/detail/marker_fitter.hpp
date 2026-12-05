#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/markers.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace bq::format::detail::native {

enum class marker { none, payload, binary, key, items, pairs };

enum class value_kind {
    string,
    payload,
    single_member,
    sequence,
    sequence_of_single_members,
    other
};

constexpr marker marker_of(std::string_view name) noexcept {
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

struct mapped_key {
    std::string_view key;
    marker role = marker::none;
    bool binary = false;
};

// The Key of a binary name is valid until the next call.
class key_mapper {
public:
    mapped_key map(std::string_view name) {
        if (decode_binary_key(name)) {
            return {binary_key_, marker::none, true};
        }
        auto const role = marker_of(name);
        if (role == marker::none && name.starts_with(markers::prefix) &&
            name.substr(1).starts_with(markers::prefix)) {
            name.remove_prefix(1);
        }
        return {name, role};
    }

private:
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

    std::string binary_key_;
};

template <source_document Tree>
constexpr value_kind mapping_value(Tree const& mapping) noexcept {
    return mapping.children().size() == 1 ? value_kind::single_member : value_kind::other;
}

class marker_fitter {
public:
    void add_member(mapped_key const& key, std::size_t index) noexcept {
        if (key.binary) {
            saw_binary_key_ = true;
        } else if (key.role != marker::none) {
            auto& found = candidate_for(key.role);
            found.index = index;
            ++found.count;
        }
    }

    void record(marker role, value_kind value) noexcept {
        only_single_members_ = only_single_members_ && value == value_kind::single_member;
        if (role != marker::none) {
            candidate_for(role).value = value;
        }
    }

    bool saw_marker() const noexcept {
        return saw_binary_key_ || std::ranges::any_of(candidates_, [](candidate const& found) {
                   return found.count != 0;
               });
    }

    value_kind sequence_value() const noexcept {
        return only_single_members_ ? value_kind::sequence_of_single_members : value_kind::sequence;
    }

    template <source_document Tree>
    value_kind fit(Tree& mapping) {
        if (fit_binary(mapping)) {
            return value_kind::payload;
        }
        if (fit_items(mapping) || fit_pairs(mapping)) {
            return value_kind::other;
        }
        return fit_payload(mapping) ? value_kind::other : mapping_value(mapping);
    }

private:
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
            return value == value_kind::sequence || value == value_kind::sequence_of_single_members;
        }
    };

    candidate& candidate_for(marker which) noexcept {
        return candidates_[static_cast<std::size_t>(which) - 1];
    }

    candidate const& candidate_for(marker which) const noexcept {
        return candidates_[static_cast<std::size_t>(which) - 1];
    }

    template <class Tree>
    static auto child(Tree& mapping, std::size_t index) {
        return std::next(mapping.children().begin(), index);
    }

    template <class Tree>
    bool fit_binary(Tree& mapping) const {
        auto const& found = candidate_for(marker::binary);
        if (found.count != 1 || found.value != value_kind::string ||
            mapping.children().size() != 1) {
            return false;
        }
        auto const encoded = payload_text(child(mapping, found.index)->second.payload());
        auto const size = base_decoded_size<base64>(encoded);
        if (!size) {
            return false;
        }
        auto& payload = mapping.payload();
        payload.resize(*size);
        (void)base_decode<base64>(encoded, std::span(payload.data(), payload.size()));
        mapping.children().clear();
        return true;
    }

    template <class Tree>
    bool fit_items(Tree& mapping) const {
        auto const& items = candidate_for(marker::items);
        auto const& key = candidate_for(marker::key);
        auto const& payload = candidate_for(marker::payload);
        if (items.count != 1 || !items.is_sequence() || !key.fits_at_most_once() ||
            !payload.fits_at_most_once() ||
            mapping.children().size() != 1 + key.count + payload.count) {
            return false;
        }
        auto const key_bytes = key.count == 1
                                   ? std::move(child(mapping, key.index)->second.payload())
                                   : typename Tree::payload_type();
        replace_children(mapping, items.index, [&](auto& item) {
            return std::pair<std::string_view, Tree&>(payload_text(key_bytes), item);
        });
        return true;
    }

    template <class Tree>
    bool fit_pairs(Tree& mapping) const {
        auto const& pairs = candidate_for(marker::pairs);
        auto const& payload = candidate_for(marker::payload);
        if (pairs.count != 1 || pairs.value != value_kind::sequence_of_single_members ||
            !payload.fits_at_most_once() || mapping.children().size() != 1 + payload.count) {
            return false;
        }
        replace_children(mapping, pairs.index, [](auto& pair) {
            auto& [key, tree] = *pair.children().begin();
            return std::pair<std::string_view, Tree&>(key, tree);
        });
        return true;
    }

    template <class Tree, class EntryOf>
    void replace_children(Tree& mapping, std::size_t marker_index, EntryOf entry_of) const {
        auto const& payload = candidate_for(marker::payload);
        if (payload.count == 1) {
            mapping.payload() = std::move(child(mapping, payload.index)->second.payload());
        }
        auto entries = std::move(child(mapping, marker_index)->second.children());
        auto& children = mapping.children();
        children.clear();
        for (auto& [ignored, value] : entries) {
            auto const [key, tree] = entry_of(value);
            children.emplace_back(key).second = std::move(tree);
        }
    }

    template <class Tree>
    bool fit_payload(Tree& mapping) const {
        auto const& found = candidate_for(marker::payload);
        if (!found.fits_once()) {
            return false;
        }
        auto const member = child(mapping, found.index);
        mapping.payload() = std::move(member->second.payload());
        mapping.children().erase(member);
        return true;
    }

    std::array<candidate, 5> candidates_{};
    bool only_single_members_ = true;
    bool saw_binary_key_ = false;
};

} // namespace bq::format::detail::native
