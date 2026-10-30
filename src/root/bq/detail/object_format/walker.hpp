#pragma once

#include <bq/base_encoding.hpp>
#include <bq/detail/object_format/events.hpp>
#include <bq/detail/object_format/markers.hpp>

#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>

namespace bq::detail::object_format {

template <structure_sink Sink, class TextCheck>
class walker {
public:
    walker(Sink& sink, TextCheck is_text) : sink_(sink), is_text_(is_text) {}

    template <document Tree>
    bool walk(Tree const& tree) {
        if (tree.children().empty()) {
            return payload_value(tree.payload());
        }
        if (is_sequence(tree)) {
            return sequence(tree);
        }
        return mapping(tree);
    }

private:
    template <class Tree>
    static bool is_sequence(Tree const& tree) {
        return tree.payload().empty() &&
               std::ranges::all_of(tree.children(),
                                   [](auto const& entry) { return entry.first.empty(); });
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        if (!sink_.begin_sequence()) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!walk(child)) {
                return false;
            }
        }
        return sink_.end_sequence();
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        if (!sink_.begin_mapping()) {
            return false;
        }
        if (!tree.payload().empty() &&
            (!sink_.member_name(markers::payload) || !payload_value(tree.payload()))) {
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
        if (is_text_(key)) {
            return name(key) && walk(child);
        }
        if (!sink_.member_name(markers::envelope) || !sink_.begin_mapping() ||
            !sink_.member_name(markers::envelope_key) || !payload_value(key)) {
            return false;
        }
        if (!is_empty(child) && (!sink_.member_name(markers::envelope_tree) || !walk(child))) {
            return false;
        }
        return sink_.end_mapping();
    }

    template <class Tree>
    static bool is_empty(Tree const& tree) {
        return tree.payload().empty() && tree.children().empty();
    }

    bool name(std::string_view key) {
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
        if (is_text_(bytes)) {
            return sink_.scalar(token_kind::string, bytes);
        }
        return sink_.begin_mapping() && sink_.member_name(markers::binary) &&
               sink_.scalar(token_kind::string, bytes | views::base_encode<base64>) &&
               sink_.end_mapping();
    }

    Sink& sink_;
    TextCheck is_text_;
};

template <document Tree, structure_sink Sink, class TextCheck>
bool walk(Tree const& tree, Sink& sink, TextCheck is_text) {
    return walker<Sink, TextCheck>(sink, is_text).walk(tree);
}

} // namespace bq::detail::object_format
