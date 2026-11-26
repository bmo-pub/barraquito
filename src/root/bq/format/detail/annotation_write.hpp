#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>

#include <span>
#include <string>
#include <string_view>

// Callers count Entries; these helpers do not.
namespace bq::detail::format::interop {

inline std::string_view escaped(std::string_view text, std::string& buffer) {
    if (reserved_dollars(text) == 0) {
        return text;
    }
    buffer.assign(1, '$');
    buffer += text;
    return buffer;
}

inline void format_descriptor(std::string& out, node_kind kind, std::string_view qualifier,
                              std::string_view anchor = {}) {
    bool const sequence = kind == node_kind::sequence;
    out.assign(prefix);
    out += sequence ? sequence_open : mapping_open;
    out += qualifier;
    out += sequence ? sequence_close : mapping_close;
    if (!anchor.empty()) {
        out += anchor_separator;
        out += anchor;
    }
}

inline void format_alias(std::string& out, std::string_view name) {
    out.assign(alias_prefix);
    out += name;
}

inline void format_typed_value(std::string& out, std::string_view type, std::string_view payload) {
    out.assign(prefix);
    out += type_open;
    out += type;
    out += type_close;
    out += payload;
}

template <document Tree>
void assign_text(Tree& tree, std::string_view text) {
    tree.payload().assign_range(std::as_bytes(std::span(text)));
}

template <document Tree>
void add_attribute(Tree& tree, std::string_view key, std::string_view value) {
    assign_text(tree.children().emplace_back(key).second, value);
}

template <document Tree>
void assign_descriptor(Tree& tree, node_kind kind, std::string_view qualifier,
                       std::string_view anchor, std::string& buffer) {
    format_descriptor(buffer, kind, qualifier, anchor);
    assign_text(tree, buffer);
}

template <document Tree>
Tree& add_typed_value(Tree& tree, std::string_view type, std::string_view payload,
                      std::string& buffer) {
    format_typed_value(buffer, type, payload);
    return tree.children().emplace_back(buffer).second;
}

} // namespace bq::detail::format::interop
