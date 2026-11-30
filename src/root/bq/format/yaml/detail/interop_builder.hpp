#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/node_kind.hpp>
#include <bq/format/yaml/detail/names.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::yaml::detail {

// ADR 0017.
template <format::detail::document Tree>
class interop_builder {
public:
    interop_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(&root_) {}

    bool begin_mapping() { return begin_container() != nullptr; }

    // A tagged or anchored mapping gets its Descriptor at once; any other only when it ends empty.
    bool begin_mapping(std::string_view tag, std::string_view anchor) {
        auto* const mapping = begin_container();
        if (mapping == nullptr) {
            return false;
        }
        if (!tag.empty() || !anchor.empty()) {
            assign_descriptor(*mapping, bq::format::annotation::node_kind::mapping, tag, anchor);
        }
        return true;
    }

    bool member_name(std::string_view name) {
        return add_key(format::detail::interop::escaped(name, escaped_));
    }

    // A Key in Document spelling, such as a Key alias or a merge key: it is not escaped.
    bool reserved_name(std::string_view name) { return add_key(name); }

    bool binary_name(std::span<std::byte const> name) {
        return member_name({reinterpret_cast<char const*>(name.data()), name.size()});
    }

    bool end_mapping() {
        auto& mapping = *frames_.back();
        if (mapping.children().empty() && mapping.payload().empty()) {
            format::detail::interop::assign_text(mapping,
                                                 format::detail::interop::mapping_descriptor);
        }
        frames_.pop_back();
        return true;
    }

    bool begin_sequence(std::string_view tag, std::string_view anchor) {
        auto* const sequence = begin_container();
        if (sequence == nullptr) {
            return false;
        }
        assign_descriptor(*sequence, bq::format::annotation::node_kind::sequence, tag, anchor);
        return true;
    }

    bool end_sequence() {
        frames_.pop_back();
        return true;
    }

    // A scalar whose Interop type the handler decided: an empty type is a string.
    bool typed_scalar(std::string_view text, std::string_view type, std::string_view anchor) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        format::detail::interop::assign_text(*target,
                                             format::detail::interop::escaped(text, escaped_));
        return (type.empty() || attribute(*target, format::detail::interop::type_key, type)) &&
               (anchor.empty() || attribute(*target, format::detail::interop::anchor_key, anchor));
    }

    bool alias(std::string_view name) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        format::detail::interop::format_alias(annotation_, name);
        format::detail::interop::assign_text(*target, annotation_);
        return true;
    }

    // Decoded `!!binary` bytes: `fill(std::span<std::byte>)` writes `size` bytes in place.
    template <class Fill>
    bool bytes(std::size_t size, Fill&& fill, std::string_view anchor) {
        auto* const target = next_value_target();
        if (target == nullptr) {
            return false;
        }
        auto& payload = target->payload();
        payload.resize(size);
        std::forward<Fill>(fill)(std::span(payload.data(), payload.size()));
        return attribute(*target, format::detail::interop::type_key, names::types::bytes) &&
               (anchor.empty() || attribute(*target, format::detail::interop::anchor_key, anchor));
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    void assign_descriptor(Tree& tree, bq::format::annotation::node_kind kind, std::string_view tag,
                           std::string_view anchor) {
        format::detail::interop::assign_descriptor(tree, kind, tag, anchor, annotation_);
    }

    bool attribute(Tree& tree, std::string_view key, std::string_view value) {
        if (!entries_.count()) {
            return false;
        }
        format::detail::interop::add_attribute(tree, key, value);
        return true;
    }

    bool add_key(std::string_view key) {
        if (!entries_.count()) {
            return false;
        }
        pending_ = &frames_.back()->children().emplace_back(key).second;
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
    std::string annotation_;
};

} // namespace bq::format::yaml::detail
