#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/events.hpp>
#include <bq/format/detail/markers.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::detail::object_format {

template <class Tag>
struct set_aside_entry {
    std::size_t position;
    Tag tag;
};

struct empty_policy {
    struct set_aside_tag {};

    template <class Tree>
    static constexpr bool end_mapping(Tree&, Tree&, std::span<set_aside_entry<set_aside_tag> const>,
                                      bool) noexcept {
        return true;
    }
};

template <class Policy, class Tree>
concept builder_policy =
    std::semiregular<typename Policy::set_aside_tag> &&
    requires(Policy& policy, Tree& tree,
             std::span<set_aside_entry<typename Policy::set_aside_tag> const> entries,
             bool saw_marker) {
        { policy.end_mapping(tree, tree, entries, saw_marker) } -> std::same_as<bool>;
    };

template <document Tree, builder_policy<Tree> Policy = empty_policy>
class builder {
public:
    builder(Tree root, std::size_t max_entries, Policy policy = {})
        : root_(std::move(root)), max_entries_(max_entries), pending_(value_target{&root_}),
          policy_(std::move(policy)) {}

    Policy& policy() noexcept { return policy_; }

    bool begin_mapping() { return begin_container(); }

    // The member goes to the set-aside Entries of its mapping, not to its Children. It counts no
    // Entry.
    bool set_aside_member(std::string_view name) {
        auto& mapping = frames_.back();
        if (!mapping.set_aside) {
            if constexpr (requires { Tree(root_.get_allocator()); }) {
                set_aside_trees_.push_back(std::make_unique<Tree>(root_.get_allocator()));
            } else {
                set_aside_trees_.push_back(std::make_unique<Tree>());
            }
            mapping.set_aside = set_aside_trees_.back().get();
            mapping.first_set_aside_entry = set_aside_entries_.size();
        }
        set_aside_entries_.push_back({mapping.tree->children().size(), {}});
        auto& [key, child] = mapping.set_aside->children().emplace_back(name);
        pending_ = value_target{&child};
        return true;
    }

    void set_aside_tag(typename Policy::set_aside_tag tag) { set_aside_entries_.back().tag = tag; }

    bool member_name(std::string_view name) {
        if (!count_entry()) {
            return false;
        }
        auto& parent = frames_.back();
        if (decode_binary_key(name)) {
            parent.saw_binary_key = true;
            add_member(std::string_view(binary_key_));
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
        add_member(name, role);
        return true;
    }

    bool binary_name(std::span<std::byte const> name) {
        if (!count_entry()) {
            return false;
        }
        add_member({reinterpret_cast<char const*>(name.data()), name.size()});
        return true;
    }

    // The finished Trees returned by the builder are valid until the next builder call.
    Tree const* end_mapping() {
        auto& mapping = frames_.back();
        if (mapping.set_aside) {
            auto const entries =
                std::span<entry_type const>(set_aside_entries_)
                    .subspan(mapping.first_set_aside_entry);
            if (!policy_.end_mapping(*mapping.tree, *mapping.set_aside, entries,
                                     mapping.saw_marker())) {
                return nullptr;
            }
            set_aside_entries_.resize(mapping.first_set_aside_entry);
            set_aside_trees_.pop_back();
            return end_container(mapping_value(*mapping.tree));
        }
        if (fit_binary(mapping)) {
            return end_container(value_kind::payload);
        }
        if (fit_items(mapping) || fit_pairs(mapping)) {
            return end_container(value_kind::other);
        }
        bool const fitted = fit_payload(mapping);
        return end_container(fitted ? value_kind::other : mapping_value(*mapping.tree));
    }

    bool begin_sequence() { return begin_container(); }

    Tree const* end_sequence() {
        return end_container(frames_.back().only_single_members
                                 ? value_kind::sequence_of_single_members
                                 : value_kind::sequence);
    }

    Tree const* scalar(token_kind kind, std::string_view text) {
        auto const target = next_value_target();
        if (!target) {
            return nullptr;
        }
        if (kind != token_kind::null) {
            target->tree->payload().assign_range(std::as_bytes(std::span(text)));
        }
        record_value(target->role,
                     kind == token_kind::string ? value_kind::string : value_kind::other);
        return target->tree;
    }

    Tree const* bytes(std::span<std::byte const> data) {
        auto const target = next_value_target();
        if (!target) {
            return nullptr;
        }
        target->tree->payload().assign_range(data);
        record_value(target->role, value_kind::payload);
        return target->tree;
    }

    // The next value gets `size` bytes that `fill(std::span<std::byte>)` writes in place.
    template <class Fill>
    Tree const* bytes(std::size_t size, Fill&& fill) {
        auto const target = next_value_target();
        if (!target) {
            return nullptr;
        }
        auto& payload = target->tree->payload();
        payload.resize(size);
        std::forward<Fill>(fill)(std::span(payload.data(), payload.size()));
        record_value(target->role, value_kind::payload);
        return target->tree;
    }

    Tree const* inject(Tree const& value, node_kind kind) {
        auto const target = next_value_target();
        if (!target || !count_entries(entries_below(value))) {
            return nullptr;
        }
        *target->tree = value;
        record_value(target->role, kind == node_kind::scalar     ? value_kind::payload
                                   : kind == node_kind::sequence ? value_kind::sequence
                                                                 : mapping_value(value));
        return target->tree;
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    using entry_type = set_aside_entry<typename Policy::set_aside_tag>;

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
            return value == value_kind::sequence || value == value_kind::sequence_of_single_members;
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
        Tree* set_aside = nullptr;
        std::size_t first_set_aside_entry = 0;
        bool saw_binary_key = false;

        candidate& candidate_for(marker which) {
            return candidates[static_cast<std::size_t>(which) - 1];
        }

        bool saw_marker() const noexcept {
            return saw_binary_key || std::ranges::any_of(candidates, [](candidate const& found) {
                       return found.count != 0;
                   });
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

    void add_member(std::string_view name, marker role = marker::none) {
        auto& [key, child] = frames_.back().tree->children().emplace_back(name);
        pending_ = value_target{&child, role};
    }

    static value_kind mapping_value(Tree const& mapping) noexcept {
        return mapping.children().size() == 1 ? value_kind::single_member : value_kind::other;
    }

    static std::size_t entries_below(Tree const& tree) {
        std::size_t entries = 0;
        for (auto const& [key, child] : tree.children()) {
            entries += 1 + entries_below(child);
        }
        return entries;
    }

    bool count_entry() { return count_entries(1); }

    bool count_entries(std::size_t count) {
        if (max_entries_ != 0 && max_entries_ - entries_ < count) {
            return false;
        }
        entries_ += count;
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

    Tree const* end_container(value_kind value) {
        auto* const tree = frames_.back().tree;
        auto const role = frames_.back().role;
        frames_.pop_back();
        record_value(role, value);
        return tree;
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
            !payload.fits_at_most_once() || mapping.tree->children().size() != 1 + payload.count) {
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
    std::vector<std::unique_ptr<Tree>> set_aside_trees_;
    std::vector<entry_type> set_aside_entries_;
    std::string binary_key_;
    Policy policy_;
};

} // namespace bq::detail::object_format
