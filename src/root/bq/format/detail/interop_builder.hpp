#pragma once

#include <bq/format/detail/events.hpp>
#include <bq/format/detail/interop_names.hpp>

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

    bool member_name(std::string_view name) {
        if (!count_entry()) {
            return false;
        }
        auto& [key, child] = frames_.back()->children().emplace_back(escaped(name));
        pending_ = &child;
        return true;
    }

    bool end_mapping() {
        if (frames_.back()->children().empty()) {
            assign(*frames_.back(), interop_names::object);
        }
        frames_.pop_back();
        return true;
    }

    bool begin_sequence() {
        if (!begin_container()) {
            return false;
        }
        assign(*frames_.back(), interop_names::array);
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
            return tagged(*target, text, interop_names::number);
        case token_kind::true_value:
        case token_kind::false_value:
            return tagged(*target, text, interop_names::boolean);
        case token_kind::null:
            assign(*target, interop_names::null);
            return true;
        default:
            assign(*target, escaped(text));
            return true;
        }
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    static void assign(Tree& tree, std::string_view text) {
        tree.payload().assign_range(std::as_bytes(std::span(text)));
    }

    bool tagged(Tree& tree, std::string_view text, std::string_view tag) {
        assign(tree, text);
        if (!count_entry()) {
            return false;
        }
        tree.children().emplace_back(tag);
        return true;
    }

    std::string_view escaped(std::string_view text) {
        if (interop_names::reserved_dollars(text) == 0) {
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
};

} // namespace bq::detail::object_format
