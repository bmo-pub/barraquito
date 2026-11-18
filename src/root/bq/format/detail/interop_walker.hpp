#pragma once

#include <bq/format/detail/anchor_scope.hpp>
#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop.hpp>
#include <bq/format/interop.hpp>

#include <concepts>
#include <string_view>

namespace bq::detail::object_format {

enum class interop_failure { none, sink_full, invalid_value, invalid_text };

// Sink results: an emitter that does not accept an event is full.
constexpr interop_failure emitted(bool accepted) noexcept {
    return accepted ? interop_failure::none : interop_failure::sink_full;
}

inline constexpr auto invalid_value = interop_failure::invalid_value;

template <class Sink>
concept interop_sink = requires(Sink& sink, std::string_view text) {
    { sink.begin_mapping(text, text) } -> std::same_as<interop_failure>;
    { sink.end_mapping() } -> std::same_as<interop_failure>;
    { sink.member_name(text) } -> std::same_as<interop_failure>;
    { sink.begin_sequence(text, text) } -> std::same_as<interop_failure>;
    { sink.end_sequence() } -> std::same_as<interop_failure>;
    { sink.scalar(text, text, text) } -> std::same_as<interop_failure>;
    { sink.alias(text) } -> std::same_as<interop_failure>;
    { sink.alias_name(text) } -> std::same_as<interop_failure>;
    { sink.merge_key_name() } -> std::same_as<interop_failure>;
};

// Classifies and validates an Interop Document, and sends Format-neutral events: the Sink fails
// with invalid_value for what its Format cannot spell. An alias must refer to a preceding anchor
// that is not one of its ancestors, as in YAML text.
template <interop_sink Sink>
class interop_walker {
public:
    explicit interop_walker(Sink& sink) : sink_(sink) {}

    template <document Tree>
    bool walk(Tree const& tree) {
        switch (bq::interop::kind(tree)) {
        case interop::node_kind::sequence:
            return sequence(tree);
        case interop::node_kind::mapping:
            return mapping(tree);
        default:
            return scalar(tree);
        }
    }

    interop_failure failure() const noexcept { return failure_; }
    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    template <class Tree>
    bool scalar(Tree const& tree) {
        Tree const* type_child = nullptr;
        Tree const* anchor_child = nullptr;
        for (auto const& [key, child] : tree.children()) {
            auto& slot = key == interop::type_key ? type_child : anchor_child;
            auto const value = payload_text(child.payload());
            if (slot != nullptr || !child.children().empty() || value.empty() || !is_text(value)) {
                return fail(interop_failure::invalid_value, child);
            }
            slot = &child;
        }
        auto const type = attribute(type_child);
        auto const anchor = attribute(anchor_child);
        if (anchor_child != nullptr) {
            if (!interop::is_anchor_name(anchor)) {
                return fail(interop_failure::invalid_value, *anchor_child);
            }
            anchors_.define(anchor);
        }
        auto const payload = payload_text(tree.payload());
        bool const typed = !type.empty() && type != interop::types::string;
        if (typed && (!payload.starts_with('$') || type == interop::types::bytes)) {
            return send(sink_.scalar(payload, type, anchor), tree);
        }
        auto const dollars = interop::reserved_dollars(payload);
        if (dollars == 1) {
            auto const name = interop::alias_name(payload);
            if (type.empty() && tree.children().empty() && !name.empty()) {
                if (!refers_to_finished_anchor(name)) {
                    return fail(interop_failure::invalid_value, tree);
                }
                return send(sink_.alias(name), tree);
            }
            return fail(interop_failure::invalid_value, tree);
        }
        auto const text = dollars == 0 ? payload : payload.substr(1);
        if (typed) {
            return send(sink_.scalar(text, type, anchor), tree);
        }
        return send(sink_.scalar(text, {}, anchor), tree);
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        auto const marker = interop::parse_marker(payload_text(tree.payload()));
        if (!marker || marker->tag == interop::types::bytes) {
            return fail(interop_failure::invalid_value, tree);
        }
        if (!open_anchor(marker->anchor, tree) ||
            !send(sink_.begin_sequence(marker->tag, marker->anchor), tree)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!key.empty()) {
                return fail(interop_failure::invalid_value, child);
            }
            if (!walk(child)) {
                return false;
            }
        }
        (void)anchors_.close();
        return send(sink_.end_sequence(), tree);
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        auto const payload = payload_text(tree.payload());
        auto marker = interop::container_marker{interop::node_kind::mapping, {}, {}};
        if (!payload.empty()) {
            auto const parsed = interop::parse_marker(payload);
            if (!parsed || parsed->tag == interop::types::bytes) {
                return fail(interop_failure::invalid_value, tree);
            }
            marker = *parsed;
        }
        if (!open_anchor(marker.anchor, tree) ||
            !send(sink_.begin_mapping(marker.tag, marker.anchor), tree)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!member_name(key, child) || !walk(child)) {
                return false;
            }
        }
        (void)anchors_.close();
        return send(sink_.end_mapping(), tree);
    }

    template <class Tree>
    bool member_name(std::string_view key, Tree const& child) {
        if (interop::reserved_dollars(key) != 1) {
            return send(sink_.member_name(bq::interop::unescaped(key)), child);
        }
        if (key == interop::merge_key) {
            return send(sink_.merge_key_name(), child);
        }
        if (auto const name = interop::alias_name(key); !name.empty()) {
            return refers_to_finished_anchor(name) ? send(sink_.alias_name(name), child)
                                                   : fail(interop_failure::invalid_value, child);
        }
        return fail(interop_failure::invalid_value, child);
    }

    template <class Tree>
    bool open_anchor(std::string_view name, Tree const& tree) {
        if (!name.empty() && !interop::is_anchor_name(name)) {
            return fail(interop_failure::invalid_value, tree);
        }
        anchors_.open(name);
        return true;
    }

    bool refers_to_finished_anchor(std::string_view name) const {
        return anchors_.resolve(name) == anchor_lookup::found;
    }

    template <class Tree>
    static std::string_view attribute(Tree const* child) noexcept {
        return child == nullptr ? std::string_view() : payload_text(child->payload());
    }

    template <class Tree>
    bool send(interop_failure failure, Tree const& tree) {
        if (failure == interop_failure::none) {
            return true;
        }
        if (failure == interop_failure::sink_full) {
            failure_ = failure;
            return false;
        }
        return fail(failure, tree);
    }

    template <class Tree>
    bool fail(interop_failure failure, Tree const& tree) {
        failure_ = failure;
        failed_tree_ = &tree;
        return false;
    }

    Sink& sink_;
    interop_failure failure_ = interop_failure::none;
    void const* failed_tree_ = nullptr;
    anchor_scope anchors_;
};

} // namespace bq::detail::object_format
