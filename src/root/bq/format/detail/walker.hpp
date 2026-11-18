#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/markers.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <ranges>
#include <span>
#include <string_view>

namespace bq::detail::object_format {

template <walker_sink Sink, class TextCheck>
class walker {
public:
    // A Key is text when is_text accepts it, at any size. A Payload is text when is_text accepts
    // it and it has at most max_payload_text_size bytes. Other Keys and Payloads are bytes.
    walker(Sink& sink, TextCheck is_text, std::size_t max_payload_text_size)
        : sink_(sink), is_text_(is_text), max_payload_text_size_(max_payload_text_size) {}

    template <document Tree>
    bool walk(Tree const& tree) {
        if (tree.children().empty()) {
            return payload_value(tree.payload());
        }
        auto const& children = tree.children();
        std::string_view const first_key = std::ranges::begin(children)->first;
        if (std::ranges::all_of(children,
                                [&](auto const& entry) { return entry.first == first_key; })) {
            if (first_key.empty() && tree.payload().empty()) {
                return sequence(tree);
            }
            if (std::ranges::next(std::ranges::begin(children)) != std::ranges::end(children)) {
                return items(tree, first_key);
            }
        } else if (has_duplicate_keys(children)) {
            return pairs(tree);
        }
        return mapping(tree);
    }

private:
    template <class Children>
    static bool has_duplicate_keys(Children const& children) {
        if constexpr (requires { children.has_duplicate_keys(); }) {
            return children.has_duplicate_keys();
        } else {
            return std::ranges::any_of(
                children, [&](auto const& entry) { return children.count(entry.first) > 1; });
        }
    }

    template <class Tree>
    bool pairs(Tree const& tree) {
        if (!sink_.begin_mapping() || !payload_member(tree) || !sink_.member_name(markers::pairs) ||
            !sink_.begin_sequence()) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!sink_.begin_mapping() || !member(key, child) || !sink_.end_mapping()) {
                return false;
            }
        }
        return sink_.end_sequence() && sink_.end_mapping();
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        return sink_.begin_sequence() && child_trees(tree) && sink_.end_sequence();
    }

    template <class Tree>
    bool items(Tree const& tree, std::string_view key) {
        if (!sink_.begin_mapping() || !payload_member(tree)) {
            return false;
        }
        if (!key.empty() && (!sink_.member_name(markers::key) || !payload_value(key))) {
            return false;
        }
        return sink_.member_name(markers::items) && sequence(tree) && sink_.end_mapping();
    }

    template <class Tree>
    bool child_trees(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (!walk(child)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool payload_member(Tree const& tree) {
        return tree.payload().empty() ||
               (sink_.member_name(markers::payload) && payload_value(tree.payload()));
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        if (!sink_.begin_mapping() || !payload_member(tree)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!member(key, child)) {
                return false;
            }
        }
        return sink_.end_mapping();
    }

    template <class Tree>
    bool member(std::string_view key, Tree const& child) {
        return name(key) && walk(child);
    }

    bool name(std::string_view key) {
        if (!is_text_(key)) {
            return sink_.binary_name(std::as_bytes(std::span(key)));
        }
        if (key.starts_with(markers::prefix)) {
            return sink_.member_name(
                std::views::join(std::array{std::string_view(&markers::prefix, 1), key}));
        }
        return sink_.member_name(key);
    }

    template <class Payload>
    bool payload_value(Payload const& payload) {
        return payload_value(payload_text(payload));
    }

    bool payload_value(std::string_view bytes) {
        if (bytes.size() <= max_payload_text_size_ && is_text_(bytes)) {
            return sink_.scalar(token_kind::string, bytes);
        }
        return sink_.bytes(std::as_bytes(std::span(bytes)));
    }

    Sink& sink_;
    TextCheck is_text_;
    std::size_t max_payload_text_size_;
};

template <document Tree, walker_sink Sink, class TextCheck>
bool walk(Tree const& tree, Sink& sink, TextCheck is_text, std::size_t max_payload_text_size) {
    return walker<Sink, TextCheck>(sink, is_text, max_payload_text_size).walk(tree);
}

} // namespace bq::detail::object_format
