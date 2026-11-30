#pragma once

#include <bq/format/bson/detail/names.hpp>
#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::bson::detail {

// ADR 0014, 0024, 0039: Interop Documents from BSON elements.
template <format::detail::document Tree>
class interop_builder {
    using node_kind = bq::format::annotation::node_kind;

public:
    interop_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries) {}

    bool begin_root() {
        frames_.push_back({&root_, false});
        return true;
    }

    bool begin_document(std::string_view key, bool array) {
        auto* const tree = add(key);
        if (tree == nullptr) {
            return false;
        }
        if (array) {
            format::detail::interop::assign_text(*tree,
                                                 format::detail::interop::sequence_descriptor);
        }
        frames_.push_back({tree, array});
        return true;
    }

    bool end_document() {
        auto& top = *frames_.back().tree;
        if (!frames_.back().array && top.children().empty()) {
            format::detail::interop::assign_text(top, format::detail::interop::mapping_descriptor);
        }
        frames_.pop_back();
        return true;
    }

    bool string(std::string_view key, element_type type, std::string_view text) {
        if (type == element_type::string) {
            return untyped(key, format::detail::interop::escaped(text, escaped_text_));
        }
        return typed(key, type, text);
    }

    bool fixed(std::string_view key, element_type type, std::string_view bytes) {
        if (type == element_type::timestamp) {
            timestamp_text const text(bytes);
            return pair(key, structural::timestamp, structural::time, text.time,
                        structural::increment, text.increment);
        }
        return typed(key, type, scalar_text(type, bytes, buffers_));
    }

    bool binary(std::string_view key, std::uint8_t subtype, std::string_view bytes) {
        auto* const tree = typed_tree(key, element_type::binary, bytes);
        if (tree == nullptr) {
            return false;
        }
        if (subtype == 0) {
            return true;
        }
        if (!entries_.count()) {
            return false;
        }
        format::detail::interop::add_attribute(
            *tree, format::detail::interop::extension_key,
            format::detail::binary::integer_text({false, subtype}, buffers_.integer));
        return true;
    }

    bool empty(std::string_view key, element_type type) { return typed(key, type, {}); }

    bool regex(std::string_view key, std::string_view pattern, std::string_view options) {
        return pair(key, structural::regex, structural::pattern,
                    format::detail::interop::escaped(pattern, escaped_text_), structural::options,
                    options);
    }

    bool raw(std::string_view key, element_type type, std::string_view bytes) {
        return typed(key, type, bytes);
    }

    Tree result() && { return std::move(root_); }

private:
    struct frame {
        Tree* tree;
        bool array;
    };

    Tree* add(std::string_view key) {
        if (!entries_.count()) {
            return nullptr;
        }
        auto& parent = frames_.back();
        auto const name =
            parent.array ? std::string_view() : format::detail::interop::escaped(key, escaped_key_);
        return &parent.tree->children().emplace_back(name).second;
    }

    bool untyped(std::string_view key, std::string_view text) {
        auto* const tree = add(key);
        if (tree == nullptr) {
            return false;
        }
        format::detail::interop::assign_text(*tree, text);
        return true;
    }

    Tree* typed_tree(std::string_view key, element_type type, std::string_view text) {
        auto* const tree = add(key);
        if (tree == nullptr || !entries_.count()) {
            return nullptr;
        }
        format::detail::interop::assign_text(*tree, text);
        format::detail::interop::add_attribute(*tree, format::detail::interop::type_key,
                                               type_name(type));
        return tree;
    }

    bool typed(std::string_view key, element_type type, std::string_view text) {
        return typed_tree(key, type, text) != nullptr;
    }

    // Timestamp and regex: a mapping with the qualifier and two untyped Children.
    bool pair(std::string_view key, std::string_view qualifier, std::string_view first_key,
              std::string_view first, std::string_view second_key, std::string_view second) {
        auto* const tree = add(key);
        if (tree == nullptr || !entries_.count() || !entries_.count()) {
            return false;
        }
        format::detail::interop::assign_descriptor(*tree, node_kind::mapping, qualifier, {},
                                                   descriptor_);
        auto& children = tree->children();
        format::detail::interop::assign_text(children.emplace_back(first_key).second, first);
        format::detail::interop::assign_text(children.emplace_back(second_key).second, second);
        return true;
    }

    Tree root_;
    format::detail::entry_limit entries_;
    std::vector<frame> frames_;
    std::string escaped_key_;
    std::string escaped_text_;
    std::string descriptor_;
    text_buffers buffers_;
};

} // namespace bq::format::bson::detail
