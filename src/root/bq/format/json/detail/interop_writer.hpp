#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/interop.hpp>
#include <bq/format/json/detail/names.hpp>
#include <bq/format/json/detail/text_check.hpp>
#include <bq/format/json/detail/token_kind.hpp>
#include <bq/format/json/error.hpp>

#include <cstddef>
#include <iterator>
#include <ranges>
#include <string_view>

namespace bq::detail::json {

// ADR 0014: JSON has no qualifiers, anchors or aliases.
template <class Emitter>
class interop_writer {
public:
    explicit interop_writer(Emitter& emitter) : emitter_(emitter) {}

    template <format::document Tree>
    bool write(Tree const& tree) {
        auto const& children = tree.children();
        auto const first = std::ranges::begin(children);
        if (first == std::ranges::end(children)) {
            switch (format::interop::descriptor_kind(format::payload_text(tree.payload()))
                        .value_or(bq::interop::node_kind::scalar)) {
            case bq::interop::node_kind::sequence:
                return sequence(tree);
            case bq::interop::node_kind::mapping:
                return mapping(tree);
            default:
                return scalar(tree, static_cast<Tree const*>(nullptr));
            }
        }
        if (std::ranges::next(first) == std::ranges::end(children) &&
            is(first->first, format::interop::type_key)) {
            return scalar(tree, &first->second);
        }
        switch (bq::interop::kind(tree)) {
        case bq::interop::node_kind::sequence:
            return sequence(tree);
        case bq::interop::node_kind::mapping:
            return mapping(tree);
        default:
            return annotated_scalar(tree);
        }
    }

    bq::json::write_errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    using errc = bq::json::write_errc;

    template <class Tree>
    bool annotated_scalar(Tree const& tree) {
        Tree const* type_child = nullptr;
        Tree const* anchor_child = nullptr;
        for (auto const& [key, child] : tree.children()) {
            bool const is_type = key == format::interop::type_key;
            if (!is_type && key != format::interop::anchor_key) {
                return fail(errc::invalid_value, child);
            }
            auto& slot = is_type ? type_child : anchor_child;
            if (slot != nullptr || !is_valid_attribute(child)) {
                return fail(errc::invalid_value, child);
            }
            slot = &child;
        }
        return anchor_child != nullptr ? fail(errc::invalid_value, tree) : scalar(tree, type_child);
    }

    // Known type names are checked first; the Attribute itself only on failure.
    template <class Tree>
    bool scalar(Tree const& tree, Tree const* type_child) {
        auto const payload = format::payload_text(tree.payload());
        auto const dollars = format::interop::reserved_dollars(payload);
        if (dollars == 1) {
            return fail_typed(tree, type_child);
        }
        auto const text = dollars == 0 ? payload : payload.substr(1);
        if (type_child == nullptr) {
            return string(tree, text);
        }
        if (!type_child->children().empty()) {
            return fail(errc::invalid_value, *type_child);
        }
        auto const type = format::payload_text(type_child->payload());
        if (is(type, names::number)) {
            return is_number_token(text) ? emitted(emitter_.scalar(token_kind::number, text))
                                         : fail(errc::invalid_value, tree);
        }
        if (is(type, names::string)) {
            return string(tree, text);
        }
        if (is(type, names::null)) {
            return emitted(emitter_.scalar(token_kind::null, std::string_view("null")));
        }
        if (is(type, names::boolean) && (text == "true" || text == "false")) {
            return emitted(emitter_.scalar(
                text == "true" ? token_kind::true_value : token_kind::false_value, text));
        }
        return fail_typed(tree, type_child);
    }

    // Compares with a short fixed name without a library call.
    static constexpr bool is(std::string_view text, std::string_view name) noexcept {
        if (text.size() != name.size()) {
            return false;
        }
        for (std::size_t i = 0; i < name.size(); ++i) {
            if (text[i] != name[i]) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool string(Tree const& tree, std::string_view text) {
        return is_wtf8(text) ? emitted(emitter_.scalar(token_kind::string, text))
                             : fail(errc::invalid_text, tree);
    }

    template <class Tree>
    static bool is_valid_attribute(Tree const& child) {
        auto const value = format::payload_text(child.payload());
        return child.children().empty() && !value.empty() && is_text(value);
    }

    // An invalid `$bq:t` fails at itself; a valid one at the scalar.
    template <class Tree>
    bool fail_typed(Tree const& tree, Tree const* type_child) {
        return type_child != nullptr && !is_valid_attribute(*type_child)
                   ? fail(errc::invalid_value, *type_child)
                   : fail(errc::invalid_value, tree);
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        if (!is_plain_descriptor(format::payload_text(tree.payload()))) {
            return fail(errc::invalid_value, tree);
        }
        if (!emitted(emitter_.begin_sequence())) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!key.empty()) {
                return fail(errc::invalid_value, child);
            }
            if (!write(child)) {
                return false;
            }
        }
        return emitted(emitter_.end_sequence());
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        auto const payload = format::payload_text(tree.payload());
        if (!payload.empty() && !is_plain_descriptor(payload)) {
            return fail(errc::invalid_value, tree);
        }
        if (!emitted(emitter_.begin_mapping())) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!member_name(key, child) || !write(child)) {
                return false;
            }
        }
        return emitted(emitter_.end_mapping());
    }

    template <class Tree>
    bool member_name(std::string_view key, Tree const& child) {
        if (format::interop::reserved_dollars(key) == 1) {
            return fail(errc::invalid_value, child);
        }
        auto const name = format::interop::unescaped(key);
        return is_wtf8(name) ? emitted(emitter_.member_name(name))
                             : fail(errc::invalid_text, child);
    }

    static constexpr bool is_plain_descriptor(std::string_view payload) noexcept {
        auto const descriptor = format::interop::parse_descriptor(payload);
        return descriptor && descriptor->qualifier.empty() && descriptor->anchor.empty();
    }

    bool emitted(bool accepted) noexcept {
        if (!accepted) {
            error_ = errc::sink_full;
        }
        return accepted;
    }

    template <class Tree>
    bool fail(errc error, Tree const& tree) noexcept {
        error_ = error;
        failed_tree_ = &tree;
        return false;
    }

    Emitter& emitter_;
    errc error_ = errc::sink_full;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::detail::json
