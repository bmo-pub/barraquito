#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop_names.hpp>

#include <iterator>
#include <optional>
#include <ranges>
#include <string_view>

namespace bq::detail::object_format {

enum class interop_failure { none, sink_full, invalid_value, invalid_text };

template <structure_sink Sink, class TextCheck, class NumberCheck>
class interop_walker {
public:
    interop_walker(Sink& sink, TextCheck is_text, NumberCheck is_number)
        : sink_(sink), is_text_(is_text), is_number_(is_number) {}

    template <document Tree>
    bool walk(Tree const& tree) {
        auto const payload = payload_text(tree.payload());
        auto const& children = tree.children();
        if (children.empty()) {
            return leaf(tree, payload);
        }
        if (std::ranges::next(std::ranges::begin(children)) == std::ranges::end(children)) {
            auto const& [key, child] = *std::ranges::begin(children);
            if (is_tag(key)) {
                return tagged(tree, payload, key, child);
            }
        }
        if (payload == interop_names::array) {
            return array(tree);
        }
        if (payload.empty() || payload == interop_names::object) {
            return object(tree);
        }
        return fail(interop_failure::invalid_value, tree);
    }

    interop_failure failure() const noexcept { return failure_; }
    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    static bool is_tag(std::string_view key) noexcept {
        return key == interop_names::number || key == interop_names::boolean ||
               key == interop_names::string;
    }

    template <class Tree>
    bool tagged(Tree const& tree, std::string_view payload, std::string_view tag,
                Tree const& tag_child) {
        if (!tag_child.payload().empty() || !tag_child.children().empty()) {
            return fail(interop_failure::invalid_value, tag_child);
        }
        if (tag == interop_names::string) {
            return string(tree, payload);
        }
        if (tag == interop_names::number) {
            return is_number_(payload) ? event(sink_.scalar(token_kind::number, payload))
                                       : fail(interop_failure::invalid_value, tree);
        }
        if (tag == interop_names::boolean && (payload == "true" || payload == "false")) {
            return event(sink_.scalar(
                payload == "true" ? token_kind::true_value : token_kind::false_value, payload));
        }
        return fail(interop_failure::invalid_value, tree);
    }

    template <class Tree>
    bool leaf(Tree const& tree, std::string_view payload) {
        if (payload == interop_names::null) {
            return event(sink_.scalar(token_kind::null, payload));
        }
        if (payload == interop_names::array) {
            return array(tree);
        }
        if (payload == interop_names::object) {
            return object(tree);
        }
        return string(tree, payload);
    }

    template <class Tree>
    bool array(Tree const& tree) {
        if (!event(sink_.begin_sequence())) {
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
        return event(sink_.end_sequence());
    }

    template <class Tree>
    bool object(Tree const& tree) {
        if (!event(sink_.begin_mapping())) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            auto const name = unescaped(child, key);
            if (!name || !event(sink_.member_name(*name)) || !walk(child)) {
                return false;
            }
        }
        return event(sink_.end_mapping());
    }

    template <class Tree>
    bool string(Tree const& tree, std::string_view text) {
        auto const value = unescaped(tree, text);
        return value && event(sink_.scalar(token_kind::string, *value));
    }

    // The text written for a Key or a string Payload, or nothing if the walk failed.
    template <class Tree>
    std::optional<std::string_view> unescaped(Tree const& tree, std::string_view text) {
        auto const dollars = interop_names::reserved_dollars(text);
        if (dollars == 1) {
            fail(interop_failure::invalid_value, tree);
            return std::nullopt;
        }
        if (!is_text_(text)) {
            fail(interop_failure::invalid_text, tree);
            return std::nullopt;
        }
        return dollars == 0 ? text : text.substr(1);
    }

    bool event(bool accepted) {
        if (!accepted && failure_ == interop_failure::none) {
            failure_ = interop_failure::sink_full;
        }
        return accepted;
    }

    template <class Tree>
    bool fail(interop_failure failure, Tree const& tree) {
        failure_ = failure;
        failed_tree_ = &tree;
        return false;
    }

    Sink& sink_;
    TextCheck is_text_;
    NumberCheck is_number_;
    interop_failure failure_ = interop_failure::none;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::detail::object_format
