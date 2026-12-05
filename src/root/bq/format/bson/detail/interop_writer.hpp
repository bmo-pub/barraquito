#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/bson/detail/names.hpp>
#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/bson/error.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/text_check.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace bq::format::bson::detail {

// ADR 0024, 0026, 0030, 0039: one traversal; `Output` is an `element_sink` of either pass. Each
// node is validated before its output, so only the measure pass can fail validation.
template <class Output>
class interop_writer {
    using node_kind = bq::format::annotation::node_kind;
    using write_errc = bq::format::bson::write_errc;

public:
    explicit interop_writer(Output& out) : out_(out) {}

    template <format::detail::source_document Tree>
    bool write(Tree const& tree) {
        if (bq::format::annotation::kind(tree) != node_kind::mapping || !is_plain_mapping(tree)) {
            return fail(tree);
        }
        return document(tree);
    }

    write_errc failure() const noexcept { return failure_; }

    void const* failed_tree() const noexcept { return failed_tree_; }

private:
    template <class Tree>
    bool document(Tree const& tree) {
        if (!out_.begin_document()) {
            return false;
        }
        for (auto const& [key, child] : tree.children()) {
            auto const name = key_text(key, child);
            if (!name ||
                !value(child, [&](element_type type) { return out_.element(type, {}, *name); })) {
                return false;
            }
        }
        return sized(out_.end_document(), tree);
    }

    template <class Tree>
    bool array(Tree const& tree) {
        if (!out_.begin_document()) {
            return false;
        }
        std::size_t index = 0;
        for (auto const& [key, child] : tree.children()) {
            if (!std::string_view(key).empty()) {
                return fail(child);
            }
            if (!value(child, [&](element_type type) { return out_.element(type, index); })) {
                return false;
            }
            ++index;
        }
        return sized(out_.end_document(), tree);
    }

    template <class Tree, class Element>
    bool value(Tree const& tree, Element const& element) {
        auto const payload = format::detail::payload_text(tree.payload());
        auto const info = format::detail::interop::scan_annotations(tree, rejects);
        switch (info.kind) {
        case node_kind::sequence:
            return has_no_qualifier_or_anchor(payload) ? element(element_type::array) && array(tree)
                                                       : fail(tree);
        case node_kind::mapping:
            return mapping(tree, payload, element);
        default:
            return annotated(tree, info, element);
        }
    }

    // A plain mapping, or a structural type named by the Descriptor qualifier.
    template <class Tree, class Element>
    bool mapping(Tree const& tree, std::string_view payload, Element const& element) {
        if (payload.empty()) {
            return element(element_type::document) && document(tree);
        }
        auto const descriptor = format::detail::interop::parse_descriptor(payload);
        if (!descriptor || descriptor->kind != node_kind::mapping || !descriptor->anchor.empty()) {
            return fail(tree);
        }
        if (descriptor->qualifier.empty()) {
            return element(element_type::document) && document(tree);
        }
        if (descriptor->qualifier == structural::timestamp) {
            return timestamp(tree, element);
        }
        if (descriptor->qualifier == structural::regex) {
            return regex(tree, element);
        }
        return fail(tree);
    }

    // Exactly two untyped Children with these Keys, in this order.
    template <class Tree>
    std::optional<std::pair<Tree const*, Tree const*>>
    fixed_children(Tree const& tree, std::string_view first_key, std::string_view second_key) {
        auto const& children = tree.children();
        if (children.size() != 2) {
            fail(tree);
            return std::nullopt;
        }
        auto const first = children.begin();
        auto const second = std::next(first);
        for (auto const& [key, child, expected] :
             {std::tuple(std::string_view(first->first), &first->second, first_key),
              std::tuple(std::string_view(second->first), &second->second, second_key)}) {
            if (key != expected || !child->children().empty()) {
                fail(*child);
                return std::nullopt;
            }
        }
        return std::pair(&first->second, &second->second);
    }

    // Timestamp: the uint64 with `increment` in the low and `time` in the high 32 bits.
    template <class Tree, class Element>
    bool timestamp(Tree const& tree, Element const& element) {
        auto const children = fixed_children(tree, structural::time, structural::increment);
        if (!children) {
            return false;
        }
        std::uint32_t time;
        if (!format::detail::binary::parse_decimal(
                format::detail::payload_text(children->first->payload()), time)) {
            return fail(*children->first);
        }
        std::uint32_t increment;
        if (!format::detail::binary::parse_decimal(
                format::detail::payload_text(children->second->payload()), increment)) {
            return fail(*children->second);
        }
        auto const value = std::uint64_t{time} << 32 | increment;
        return element(element_type::timestamp) &&
               out_.put_bytes(little_endian_bytes(value, 8, scratch_));
    }

    // Regex: two cstrings; the options only `imsux`, written sorted.
    template <class Tree, class Element>
    bool regex(Tree const& tree, Element const& element) {
        auto const children = fixed_children(tree, structural::pattern, structural::options);
        if (!children) {
            return false;
        }
        auto const pattern = regex_part(*children->first);
        auto const options = regex_part(*children->second);
        if (!pattern || !options) {
            return false;
        }
        constexpr std::string_view allowed = "imsux";
        if (options->find_first_not_of(allowed) != std::string_view::npos) {
            return fail(*children->second);
        }
        scratch_.assign(*options);
        std::ranges::sort(scratch_);
        return element(element_type::regex) && out_.put_bytes(*pattern) && out_.put(0) &&
               out_.put_bytes(scratch_) && out_.put(0);
    }

    // A regex cstring: unescaped text, UTF-8, without `0x00`.
    template <class Tree>
    std::optional<std::string_view> regex_part(Tree const& part) {
        auto const payload = format::detail::payload_text(part.payload());
        if (format::detail::interop::reserved_dollars(payload) == 1 || payload.contains('\0')) {
            fail(part);
            return std::nullopt;
        }
        if (!format::detail::is_utf8(payload)) {
            fail(part, write_errc::invalid_text);
            return std::nullopt;
        }
        return format::detail::interop::unescaped(payload);
    }

    static constexpr auto rejects = [](format::detail::interop::attribute_kind kind,
                                       std::size_t position, auto const&) {
        using enum format::detail::interop::attribute_kind;
        return kind == anchor || (kind == extension && position != 0);
    };

    // Attributes only: one `$bq:t`, and one `$bq:x` on `binData`.
    template <class Tree, class Element>
    bool annotated(Tree const& tree, format::detail::interop::annotation_info<Tree> const& info,
                   Element const& element) {
        if (info.rejected != nullptr) {
            return fail(*info.rejected);
        }
        auto const* type_child = info.type;
        auto const* extension_child = info.first_extension;
        auto type = element_type::string;
        if (type_child != nullptr) {
            auto const found = type_of_name(format::detail::payload_text(type_child->payload()));
            if (!found) {
                return fail(*type_child);
            }
            type = *found;
        }
        std::uint8_t subtype = 0;
        if (extension_child != nullptr) {
            auto const parsed =
                binary_subtype(format::detail::payload_text(extension_child->payload()));
            if (type != element_type::binary || !parsed) {
                return fail(*extension_child);
            }
            subtype = *parsed;
        }
        return typed(type, format::detail::payload_text(tree.payload()), subtype, tree, element);
    }

    template <class Tree, class Element>
    bool typed(element_type type, std::string_view payload, std::uint8_t subtype, Tree const& tree,
               Element const& element) {
        switch (type) {
        case element_type::string: {
            auto const dollars = format::detail::interop::reserved_dollars(payload);
            if (dollars == 1) {
                return fail(tree);
            }
            return text(element_type::string, format::detail::interop::unescaped(payload), tree,
                        element);
        }
        case element_type::javascript:
        case element_type::symbol:
            return text(type, payload, tree, element);
        case element_type::binary:
            return element(type) && sized(out_.binary(subtype, payload), tree);
        case element_type::db_pointer:
        case element_type::javascript_with_scope:
            if (!raw_value_fits(type, payload)) {
                return fail(tree);
            }
            return element(type) && out_.put_bytes(payload);
        default: {
            auto const bytes = scalar_bytes(type, payload, scratch_);
            if (!bytes) {
                return fail(tree);
            }
            return element(type) && out_.put_bytes(*bytes);
        }
        }
    }

    template <class Tree, class Element>
    bool text(element_type type, std::string_view payload, Tree const& tree,
              Element const& element) {
        if (!format::detail::is_utf8(payload)) {
            return fail(tree, write_errc::invalid_text);
        }
        return element(type) && sized(out_.string(payload), tree);
    }

    template <class Tree>
    std::optional<std::string_view> key_text(std::string_view key, Tree const& child) {
        if (format::detail::interop::reserved_dollars(key) == 1) {
            fail(child);
            return std::nullopt;
        }
        if (!format::detail::is_utf8(key)) {
            fail(child, write_errc::invalid_text);
            return std::nullopt;
        }
        if (key.contains('\0')) {
            fail(child);
            return std::nullopt;
        }
        return format::detail::interop::unescaped(key);
    }

    static bool has_no_qualifier_or_anchor(std::string_view payload) noexcept {
        auto const descriptor = format::detail::interop::parse_descriptor(payload);
        return descriptor && descriptor->qualifier.empty() && descriptor->anchor.empty();
    }

    template <class Tree>
    static bool is_plain_mapping(Tree const& tree) {
        auto const payload = format::detail::payload_text(tree.payload());
        return payload.empty() ||
               (format::detail::interop::descriptor_kind(payload) == node_kind::mapping &&
                has_no_qualifier_or_anchor(payload));
    }

    template <class Tree>
    bool fail(Tree const& tree, write_errc errc = write_errc::invalid_value) noexcept {
        failure_ = errc;
        failed_tree_ = &tree;
        return false;
    }

    template <class Tree>
    bool sized(bool ok, Tree const& tree) noexcept {
        return ok || fail(tree);
    }

    Output& out_;
    std::string scratch_;
    void const* failed_tree_ = nullptr;
    write_errc failure_ = write_errc::invalid_value;
};

} // namespace bq::format::bson::detail
