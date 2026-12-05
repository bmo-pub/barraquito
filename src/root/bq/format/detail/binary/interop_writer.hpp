#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/names.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>

namespace bq::format::detail::binary {

// ADR 0024, 0026, 0030.
template <head_codec Codec, class Names, class Emitter>
class interop_writer {
public:
    explicit interop_writer(Emitter& emitter) : emitter_(emitter) {}

    template <source_document Tree>
    bool write(Tree const& tree) {
        auto const info = interop::scan_annotations(tree, rejects);
        switch (info.kind) {
        case bq::format::annotation::node_kind::sequence:
            return sequence(tree);
        case bq::format::annotation::node_kind::mapping:
            return mapping(tree);
        default:
            return annotated_scalar(tree, info);
        }
    }

    bool invalid() const noexcept { return failed_tree_ != nullptr; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    static constexpr auto rejects = [](interop::attribute_kind kind, std::size_t position,
                                       auto const& child) {
        switch (kind) {
        case interop::attribute_kind::type:
            return !interop::valid_attribute(child);
        case interop::attribute_kind::extension:
            return !Names::is_extension(position, payload_text(child.payload()));
        default:
            return true;
        }
    };

    template <class Tree>
    bool annotated_scalar(Tree const& tree, interop::annotation_info<Tree> const& info) {
        if (info.rejected != nullptr) {
            return fail(*info.rejected);
        }
        auto const* type_child = info.type;
        auto const* extension_child = info.first_extension;
        if (type_child != nullptr && !interop::valid_attribute(*type_child)) {
            return fail(*type_child);
        }
        auto const type =
            type_child == nullptr ? Names::string : payload_text(type_child->payload());
        if (extension_child != nullptr && !Names::takes_extensions(type)) {
            return fail(*extension_child);
        }
        auto const payload = payload_text(tree.payload());
        if constexpr (Codec::has_tags) {
            return tags(tree) && typed_scalar(type, payload, tree);
        } else {
            if (extension_child != nullptr) {
                std::int8_t ext_type = 0;
                parse_decimal(payload_text(extension_child->payload()), ext_type);
                return emitted(emitter_.ext(ext_type, payload), tree);
            }
            return typed_scalar(type, payload, tree);
        }
    }

    template <class Tree>
    bool typed_scalar(std::string_view type, std::string_view payload, Tree const& tree) {
        if (type == Names::string) {
            auto const dollars = interop::reserved_dollars(payload);
            if (dollars == 1) {
                return fail(tree);
            }
            return emitted(emitter_.text(dollars == 0 ? payload : payload.substr(1)), tree);
        }
        if (type == Names::binary) {
            return emitted(emitter_.bytes(payload), tree);
        }
        if constexpr (Names::has_bignum) {
            if (type == Names::bignum) {
                bool negative;
                if (!parse_big_integer(payload, negative, scratch_)) {
                    return fail(tree);
                }
                return emitter_.tag(negative ? negative_bignum_tag : positive_bignum_tag) &&
                       emitter_.bytes(scratch_);
            }
        }
        item_head head;
        if (!Names::scalar_head(type, payload, head)) {
            return fail(tree);
        }
        if (has_data(head.kind)) {
            return emitted(emitter_.scalar(head, payload), tree);
        }
        return emitter_.scalar(head);
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        auto const qualifier = tag_qualifier(payload_text(tree.payload()));
        if (!qualifier || !no_attributes(tree)) {
            return fail_unless_failed(tree);
        }
        if (!qualifier_tags(*qualifier) ||
            !emitted(emitter_.begin_array(tree.children().size()), tree)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!std::string_view(key).empty()) {
                return fail(child);
            }
            if (!write(child)) {
                return false;
            }
        }
        return emitter_.end_array();
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        auto const payload = payload_text(tree.payload());
        auto const qualifier = payload.empty() ? std::string_view() : tag_qualifier(payload);
        if (!qualifier || !no_attributes(tree)) {
            return fail_unless_failed(tree);
        }
        if (!qualifier_tags(*qualifier) ||
            !emitted(emitter_.begin_map(tree.children().size()), tree)) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!map_key(key, child) || !write(child)) {
                return false;
            }
        }
        return emitter_.end_map();
    }

    template <class Tree>
    bool map_key(std::string_view key, Tree const& child) {
        if (interop::reserved_dollars(key) != 1) {
            return emitted(emitter_.key(interop::unescaped(key)), child);
        }
        if constexpr (text_keys_only<Codec>) {
            return fail(child);
        } else {
            auto const typed = interop::parse_typed_value(key);
            return typed ? typed_scalar(typed->type, typed->payload, child) : fail(child);
        }
    }

    // ADR 0026: a container's tags are in its qualifier only.
    template <class Tree>
    bool no_attributes(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (interop::attribute_of(key)) {
                return fail(child);
            }
        }
        return true;
    }

    template <class Tree>
    bool tags(Tree const& tree) {
        for (auto const& [key, child] : tree.children()) {
            if (interop::attribute_of(key) == interop::attribute_kind::extension) {
                std::uint64_t tag = 0;
                parse_decimal(payload_text(child.payload()), tag);
                if (!emitter_.tag(tag)) {
                    return false;
                }
            }
        }
        return true;
    }

    static std::optional<std::string_view> tag_qualifier(std::string_view payload) noexcept {
        auto const descriptor = interop::parse_descriptor(payload);
        if (!descriptor || !descriptor->anchor.empty()) {
            return std::nullopt;
        }
        auto const qualifier = descriptor->qualifier;
        if (!qualifier.empty()) {
            if (!Codec::has_tags) {
                return std::nullopt;
            }
            for (auto const tag : qualifier | std::views::split(tag_separator)) {
                std::uint64_t value;
                if (!parse_decimal(std::string_view(tag), value)) {
                    return std::nullopt;
                }
            }
        }
        return qualifier;
    }

    bool qualifier_tags(std::string_view qualifier) {
        if (qualifier.empty()) {
            return true;
        }
        for (auto const tag : qualifier | std::views::split(tag_separator)) {
            std::uint64_t value = 0;
            parse_decimal(std::string_view(tag), value);
            if (!emitter_.tag(value)) {
                return false;
            }
        }
        return true;
    }

    template <class Tree>
    bool emitted(bool written, Tree const& tree) noexcept {
        return written || (emitter_.too_large() && fail(tree));
    }

    template <class Tree>
    bool fail(Tree const& tree) noexcept {
        failed_tree_ = &tree;
        return false;
    }

    template <class Tree>
    bool fail_unless_failed(Tree const& tree) noexcept {
        return failed_tree_ != nullptr ? false : fail(tree);
    }

    Emitter& emitter_;
    std::string scratch_;
    void const* failed_tree_ = nullptr;
};

} // namespace bq::format::detail::binary
