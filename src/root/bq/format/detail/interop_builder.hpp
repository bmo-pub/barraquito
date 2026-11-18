#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::detail::object_format {

template <document Tree>
class interop_builder {
public:
    interop_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), max_entries_(max_entries), pending_(&root_) {}

    bool begin_mapping() { return begin_container(); }

    // A tagged or anchored mapping gets its marker at once; any other only when it ends empty.
    bool begin_mapping(std::string_view tag, std::string_view anchor = {}) {
        if (!begin_container()) {
            return false;
        }
        if (!tag.empty() || !anchor.empty()) {
            assign_marker(node_kind::mapping, tag, anchor);
        }
        return true;
    }

    bool member_name(std::string_view name) {
        if (!count_entry()) {
            return false;
        }
        auto& [key, child] = frames_.back()->children().emplace_back(escaped(name));
        pending_ = &child;
        return true;
    }

    // A Key in Document spelling, such as a Key alias or a merge key: it is not escaped.
    bool reserved_name(std::string_view name) {
        if (!count_entry()) {
            return false;
        }
        pending_ = &frames_.back()->children().emplace_back(name).second;
        return true;
    }

    bool binary_name(std::span<std::byte const> name) {
        return member_name({reinterpret_cast<char const*>(name.data()), name.size()});
    }

    bool end_mapping() {
        auto& mapping = *frames_.back();
        if (mapping.children().empty() && mapping.payload().empty()) {
            assign(mapping, interop::mapping_marker);
        }
        frames_.pop_back();
        return true;
    }

    bool begin_sequence() { return begin_sequence({}); }

    bool begin_sequence(std::string_view tag, std::string_view anchor = {}) {
        if (!begin_container()) {
            return false;
        }
        assign_marker(node_kind::sequence, tag, anchor);
        return true;
    }

    bool end_sequence() {
        frames_.pop_back();
        return true;
    }

    bool scalar(token_kind kind, std::string_view text) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        switch (kind) {
        case token_kind::number:
            return typed(*target, text, interop::types::number);
        case token_kind::true_value:
        case token_kind::false_value:
            return typed(*target, text, interop::types::boolean);
        case token_kind::null:
            return typed(*target, text, interop::types::null);
        default:
            assign(*target, escaped(text));
            return true;
        }
    }

    // A scalar whose Interop type the Format decided: an empty type is a string.
    bool typed_scalar(std::string_view text, std::string_view type, std::string_view anchor = {}) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        if (type.empty()) {
            assign(*target, escaped(text));
        } else if (!typed(*target, text, type)) {
            return false;
        }
        return anchor.empty() || attribute(*target, interop::anchor_key, anchor);
    }

    // A value alias: the leaf `$bq:*name`.
    bool alias(std::string_view name) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        marker_.assign(interop::alias_prefix);
        marker_ += name;
        assign(*target, marker_);
        return true;
    }

    // Decoded `!!binary` bytes: `fill(std::span<std::byte>)` writes `size` bytes in place.
    template <class Fill>
    bool bytes(std::size_t size, Fill&& fill, std::string_view anchor = {}) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        auto& payload = target->payload();
        payload.resize(size);
        std::forward<Fill>(fill)(std::span(payload.data(), payload.size()));
        return attribute(*target, interop::type_key, interop::types::bytes) &&
               (anchor.empty() || attribute(*target, interop::anchor_key, anchor));
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    static void assign(Tree& tree, std::string_view text) {
        tree.payload().assign_range(std::as_bytes(std::span(text)));
    }

    void assign_marker(node_kind kind, std::string_view tag, std::string_view anchor) {
        interop::format_marker(marker_, kind, tag, anchor);
        assign(*frames_.back(), marker_);
    }

    bool typed(Tree& tree, std::string_view text, std::string_view type) {
        assign(tree, escaped(text));
        return attribute(tree, interop::type_key, type);
    }

    bool attribute(Tree& tree, std::string_view key, std::string_view value) {
        if (!count_entry()) {
            return false;
        }
        assign(tree.children().emplace_back(key).second, value);
        return true;
    }

    std::string_view escaped(std::string_view text) {
        if (interop::reserved_dollars(text) == 0) {
            return text;
        }
        escaped_.assign(1, '$');
        escaped_ += text;
        return escaped_;
    }

    bool count_entry() {
        if (max_entries_ != 0 && entries_ == max_entries_) {
            return false;
        }
        ++entries_;
        return true;
    }

    Tree* next_value_target() {
        if (pending_ != nullptr) {
            return std::exchange(pending_, nullptr);
        }
        if (!count_entry()) {
            return nullptr;
        }
        return &frames_.back()->children().emplace_back(std::string_view()).second;
    }

    bool begin_container() {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        frames_.push_back(target);
        return true;
    }

    Tree root_;
    std::size_t max_entries_;
    std::size_t entries_ = 1;
    Tree* pending_;
    std::vector<Tree*> frames_;
    std::string escaped_;
    std::string marker_;
};

} // namespace bq::detail::object_format
