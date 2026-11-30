#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/marker_fitter.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/yaml/detail/anchors.hpp>

#include <cstddef>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::yaml::detail {

// Merge key values are set aside and merged when their mapping ends (ADR 0016, 0033).
template <format::detail::document Tree>
class native_builder {
public:
    native_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(target{&root_}) {}

    bool begin_mapping() { return begin_container(); }

    // It counts no Entry.
    void merge_key(std::string_view name) {
        auto& mapping = frames_.back();
        if (!mapping.merges) {
            merges_.push_back({using_allocator_of(root_), merge_entries_.size()});
            mapping.merges = &merges_.back();
        }
        merge_entries_.push_back({mapping.tree->children().size(), merge_key_source_kind::none});
        auto& [key, child] = mapping.merges->values.children().emplace_back(name);
        pending_ = target{&child};
    }

    void merge_source(merge_key_source_kind kind) noexcept { merge_entries_.back().kind = kind; }

    bool member_name(std::string_view name) {
        if (!entries_.count()) {
            return false;
        }
        auto& parent = frames_.back();
        auto const mapped = keys_.map(name);
        parent.fitter.add_member(mapped, parent.tree->children().size());
        add_member(mapped.key, mapped.role);
        return true;
    }

    // A `!!binary` Key: its bytes are the Key. It is not a Marker.
    bool binary_name(std::span<std::byte const> name) {
        if (!entries_.count()) {
            return false;
        }
        add_member({reinterpret_cast<char const*>(name.data()), name.size()});
        return true;
    }

    // The finished Trees returned by the builder are valid until the next builder call. Null when
    // the mapping has both a merge key and a Marker Key.
    Tree const* end_mapping() {
        auto& mapping = frames_.back();
        if (!mapping.merges) {
            return end_container(mapping.fitter.fit(*mapping.tree));
        }
        if (mapping.fitter.saw_marker()) {
            return nullptr;
        }
        apply_merges(*mapping.tree, *mapping.merges);
        merge_entries_.resize(mapping.merges->first_entry);
        merges_.pop_back();
        return end_container(format::detail::native::mapping_value(*mapping.tree));
    }

    bool begin_sequence() { return begin_container(); }

    Tree const* end_sequence() { return end_container(frames_.back().fitter.sequence_value()); }

    Tree const* scalar(std::string_view text) {
        auto const value = next_target();
        if (!value) {
            return nullptr;
        }
        value->tree->payload().assign_range(std::as_bytes(std::span(text)));
        record(value->role, format::detail::native::value_kind::string);
        return value->tree;
    }

    // A `!!binary` value: `size` bytes that `fill(std::span<std::byte>)` writes in place.
    template <class Fill>
    Tree const* bytes(std::size_t size, Fill&& fill) {
        auto const value = next_target();
        if (!value) {
            return nullptr;
        }
        auto& payload = value->tree->payload();
        payload.resize(size);
        std::forward<Fill>(fill)(std::span(payload.data(), payload.size()));
        record(value->role, format::detail::native::value_kind::payload);
        return value->tree;
    }

    Tree const* alias(Tree const& anchored, node_kind kind, std::size_t entries_below) {
        auto const value = next_target();
        if (!value || !entries_.count(entries_below)) {
            return nullptr;
        }
        *value->tree = anchored;
        record(value->role, kind == node_kind::scalar ? format::detail::native::value_kind::payload
                            : kind == node_kind::sequence
                                ? format::detail::native::value_kind::sequence
                                : format::detail::native::mapping_value(anchored));
        return value->tree;
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    struct target {
        Tree* tree;
        format::detail::native::marker role = format::detail::native::marker::none;
    };

    struct merge_entry {
        std::size_t position;
        merge_key_source_kind kind;
    };

    struct merge_set {
        Tree values;
        std::size_t first_entry;
    };

    struct frame {
        Tree* tree;
        format::detail::native::marker role;
        format::detail::native::marker_fitter fitter{};
        merge_set* merges = nullptr;
    };

    void apply_merges(Tree& mapping, merge_set const& set_aside) {
        sources_.clear();
        auto entry = merge_entries_.begin() + static_cast<std::ptrdiff_t>(set_aside.first_entry);
        for (auto const& [key, value] : set_aside.values.children()) {
            if (entry->kind == merge_key_source_kind::mapping) {
                sources_.push_back({entry->position, &value});
            } else {
                for (auto const& [ignored, element] : value.children()) {
                    sources_.push_back({entry->position, &element});
                }
            }
            ++entry;
        }
        apply_merge_keys(mapping, std::span<merge_key_source<Tree> const>(sources_));
    }

    void add_member(std::string_view name,
                    format::detail::native::marker role = format::detail::native::marker::none) {
        auto& [key, child] = frames_.back().tree->children().emplace_back(name);
        pending_ = target{&child, role};
    }

    std::optional<target> next_target() {
        if (pending_) {
            return std::exchange(pending_, std::nullopt);
        }
        if (!entries_.count()) {
            return std::nullopt;
        }
        auto& [key, child] = frames_.back().tree->children().emplace_back(std::string_view());
        return target{&child};
    }

    bool begin_container() {
        auto const value = next_target();
        if (!value) {
            return false;
        }
        frames_.push_back({value->tree, value->role});
        return true;
    }

    Tree const* end_container(format::detail::native::value_kind value) {
        auto* const tree = frames_.back().tree;
        auto const role = frames_.back().role;
        frames_.pop_back();
        record(role, value);
        return tree;
    }

    void record(format::detail::native::marker role, format::detail::native::value_kind value) {
        if (!frames_.empty()) {
            frames_.back().fitter.record(role, value);
        }
    }

    Tree root_;
    format::detail::entry_limit entries_;
    std::optional<target> pending_;
    std::vector<frame> frames_;
    std::deque<merge_set> merges_;
    std::vector<merge_entry> merge_entries_;
    std::vector<merge_key_source<Tree>> sources_;
    format::detail::native::key_mapper keys_;
};

} // namespace bq::format::yaml::detail
