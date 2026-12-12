#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/flow.hpp>
#include <bq/format/yaml/detail/anchor_scope.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>
#include <bq/format/yaml/detail/names.hpp>
#include <bq/format/yaml/detail/scalar_style.hpp>
#include <bq/format/yaml/error.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace bq::format::yaml::detail {

// A type is written as a tag unless the token, written plain, reads back under the Core schema as
// that type.
template <class Emitter>
class interop_writer {
public:
    interop_writer(Emitter& emitter, bool ascii) : emitter_(emitter), ascii_(ascii) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& tree) {
        auto const info = format::detail::interop::scan_annotations(tree, rejects);
        switch (info.kind) {
        case bq::format::annotation::node_kind::sequence:
            return sequence(tree);
        case bq::format::annotation::node_kind::mapping:
            return mapping(tree);
        default:
            return scalar(tree, info);
        }
    }

    bq::format::yaml::write_errc error() const noexcept { return error_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    using errc = bq::format::yaml::write_errc;

    static constexpr auto rejects = [](format::detail::interop::attribute_kind kind, std::size_t,
                                       auto const& child) {
        namespace interop = format::detail::interop;
        if (kind == interop::attribute_kind::extension || !interop::valid_attribute(child)) {
            return true;
        }
        return kind == interop::attribute_kind::anchor &&
               !interop::is_anchor_name(format::detail::payload_text(child.payload()));
    };

    template <class Tree>
    bool scalar(Tree const& tree, format::detail::interop::annotation_info<Tree> const& info) {
        if (info.rejected != nullptr) {
            return fail(*info.rejected);
        }
        if (info.type != nullptr && !format::detail::interop::valid_attribute(*info.type)) {
            return fail(*info.type);
        }
        auto const type = attribute(info.type);
        auto const anchor = attribute(info.anchor);
        if (!writable_name(type)) {
            return fail(*info.type);
        }
        if (!writable_name(anchor)) {
            return fail(*info.anchor);
        }
        if (info.anchor != nullptr) {
            anchors_.define(anchor);
        }
        if (!type.empty() && !names::is_own_name(type)) {
            return fail(*info.type);
        }
        auto const payload = format::detail::payload_text(tree.payload());
        bool const typed = !type.empty() && type != names::types::string;
        if (typed && (!payload.starts_with('$') || type == names::types::bytes)) {
            return typed_scalar(payload, type, anchor, tree);
        }
        auto const dollars = format::detail::interop::reserved_dollars(payload);
        if (dollars == 1) {
            auto const name = format::detail::interop::alias_name(payload);
            if (type.empty() && tree.children().empty() && !name.empty() && writable_name(name) &&
                refers_to_finished_anchor(name)) {
                return emitted(emitter_.alias(name));
            }
            return fail(tree);
        }
        auto const text = dollars == 0 ? payload : payload.substr(1);
        return typed_scalar(text, typed ? type : std::string_view(), anchor, tree);
    }

    template <class Tree>
    bool typed_scalar(std::string_view text, std::string_view type, std::string_view anchor,
                      Tree const& tree) {
        namespace types = names::types;
        emitter_.anchor(anchor);
        if (type == types::bytes || (type.empty() && !is_text(text))) {
            return emitted(emitter_.bytes(bytes_of(text)));
        }
        if (!is_text(text)) {
            return fail(tree);
        }
        if (type.empty()) {
            return emitted(emitter_.scalar(text));
        }
        if (type == types::binary) {
            return emitted(emitter_.tagged_string(type, text));
        }
        if (type == types::null && text.empty()) {
            return emitted(emitter_.empty_null());
        }
        return core_type(text) == type ? emitted(emitter_.plain_scalar(text))
                                       : emitted(emitter_.tagged_scalar(type, text));
    }

    template <class Tree>
    bool sequence(Tree const& tree) {
        auto const descriptor =
            format::detail::interop::parse_descriptor(format::detail::payload_text(tree.payload()));
        if (!descriptor || !is_container_qualifier(descriptor->qualifier) ||
            !writable_name(descriptor->qualifier)) {
            return fail(tree);
        }
        if (descriptor->qualifier.empty() && descriptor->anchor.empty() && flow(tree)) {
            return emitted(emitter_.flow_sequence(
                format::detail::flow_texts(tree.children(), format::detail::interop_flow_text)));
        }
        if (!open_anchor(descriptor->anchor, tree) ||
            !emitted(emitter_.begin_sequence(descriptor->qualifier, descriptor->anchor))) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!key.empty()) {
                return fail(child);
            }
            if (!write(child)) {
                return false;
            }
        }
        (void)anchors_.close();
        return emitted(emitter_.end_sequence());
    }

    template <class Tree>
    bool flow(Tree const& tree) const {
        auto const written_size = [this](std::string_view text) -> std::optional<std::size_t> {
            return is_text(text) ? emitter_.flow_element_size(text) : std::nullopt;
        };
        return format::detail::fits_flow(emitter_, tree.children(),
                                         format::detail::interop_flow_text, written_size);
    }

    template <class Tree>
    bool mapping(Tree const& tree) {
        auto const payload = format::detail::payload_text(tree.payload());
        auto descriptor =
            format::detail::interop::descriptor{bq::format::annotation::node_kind::mapping, {}, {}};
        if (!payload.empty()) {
            auto const parsed = format::detail::interop::parse_descriptor(payload);
            if (!parsed || !is_container_qualifier(parsed->qualifier) ||
                !writable_name(parsed->qualifier)) {
                return fail(tree);
            }
            descriptor = *parsed;
        }
        if (!open_anchor(descriptor.anchor, tree) ||
            !emitted(emitter_.begin_mapping(descriptor.qualifier, descriptor.anchor))) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            if (!member_name(key, child) || !write(child)) {
                return false;
            }
        }
        (void)anchors_.close();
        return emitted(emitter_.end_mapping());
    }

    template <class Tree>
    bool member_name(std::string_view key, Tree const& child) {
        if (format::detail::interop::reserved_dollars(key) != 1) {
            auto const name = format::detail::interop::unescaped(key);
            return is_text(name) ? emitted(emitter_.member_name(name))
                                 : emitted(emitter_.binary_key(bytes_of(name)));
        }
        if (key == names::merge_key) {
            return emitted(emitter_.merge_key());
        }
        auto const name = format::detail::interop::alias_name(key);
        if (!name.empty() && writable_name(name) && refers_to_finished_anchor(name)) {
            return emitted(emitter_.alias_key(name));
        }
        return fail(child);
    }

    template <class Tree>
    bool open_anchor(std::string_view name, Tree const& tree) {
        if (!name.empty() &&
            (!format::detail::interop::is_anchor_name(name) || !writable_name(name))) {
            return fail(tree);
        }
        anchors_.open(name);
        return true;
    }

    static constexpr bool is_container_qualifier(std::string_view qualifier) noexcept {
        return qualifier.empty() ||
               (qualifier != names::types::bytes && names::is_own_name(qualifier));
    }

    // An anchor name or a tag has no escape, so `ascii` output cannot hold a non-ASCII one.
    bool writable_name(std::string_view name) const noexcept {
        return !ascii_ || std::ranges::none_of(
                              name, [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
    }

    bool refers_to_finished_anchor(std::string_view name) const {
        return anchors_.resolve(name) == anchor_lookup::found;
    }

    template <class Tree>
    static std::string_view attribute(Tree const* child) noexcept {
        return child == nullptr ? std::string_view()
                                : format::detail::payload_text(child->payload());
    }

    static std::span<std::byte const> bytes_of(std::string_view text) noexcept {
        return std::as_bytes(std::span(text));
    }

    bool emitted(bool accepted) noexcept {
        if (!accepted) {
            error_ = errc::sink_full;
        }
        return accepted;
    }

    template <class Tree>
    bool fail(Tree const& tree) noexcept {
        error_ = errc::invalid_value;
        failed_tree_ = &tree;
        return false;
    }

    Emitter& emitter_;
    bool ascii_;
    errc error_ = errc::sink_full;
    void const* failed_tree_ = nullptr;
    anchor_scope anchors_;
};

} // namespace bq::format::yaml::detail
