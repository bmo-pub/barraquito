#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/json/detail/names.hpp>
#include <bq/format/json/detail/token_kind.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::json::detail {

// ADR 0014.
template <format::detail::document Tree>
class interop_builder {
public:
    interop_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(&root_) {}

    bool begin_mapping() { return begin_container() != nullptr; }

    bool member_name(std::string_view name) {
        if (!entries_.count()) {
            return false;
        }
        auto& [key, child] = frames_.back()->children().emplace_back(
            format::detail::interop::escaped(name, escaped_));
        pending_ = &child;
        return true;
    }

    bool end_mapping() {
        auto& mapping = *frames_.back();
        if (mapping.children().empty()) {
            format::detail::interop::assign_text(mapping,
                                                 format::detail::interop::mapping_descriptor);
        }
        frames_.pop_back();
        return true;
    }

    bool begin_sequence() {
        auto* const sequence = begin_container();
        if (sequence == nullptr) {
            return false;
        }
        format::detail::interop::assign_text(*sequence,
                                             format::detail::interop::sequence_descriptor);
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
        format::detail::interop::assign_text(*target,
                                             format::detail::interop::escaped(text, escaped_));
        switch (kind) {
        case token_kind::number:
            return type(*target, names::number);
        case token_kind::true_value:
        case token_kind::false_value:
            return type(*target, names::boolean);
        case token_kind::null:
            return type(*target, names::null);
        default:
            return true;
        }
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    bool type(Tree& tree, std::string_view name) {
        if (!entries_.count()) {
            return false;
        }
        format::detail::interop::add_attribute(tree, format::detail::interop::type_key, name);
        return true;
    }

    Tree* next_value_target() {
        if (pending_ != nullptr) {
            return std::exchange(pending_, nullptr);
        }
        if (!entries_.count()) {
            return nullptr;
        }
        return &frames_.back()->children().emplace_back(std::string_view()).second;
    }

    Tree* begin_container() {
        auto* const target = next_value_target();
        if (target != nullptr) {
            frames_.push_back(target);
        }
        return target;
    }

    Tree root_;
    format::detail::entry_limit entries_;
    Tree* pending_;
    std::vector<Tree*> frames_;
    std::string escaped_;
};

} // namespace bq::format::json::detail
