#pragma once

#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/names.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/detail/binary/parser.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::detail::binary {

// ADR 0024: a tagged byte string up to this size is a `bignum`; above it, `bin`.
inline constexpr std::size_t max_bignum_size = 4096;

// ADR 0014, 0024.
template <document Tree, class Names>
class interop_reader {
    using node_kind = bq::format::annotation::node_kind;

public:
    interop_reader(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(&root_) {}

    bool begin_container(item_head const& head, tag_list tags) {
        auto* const target = next_target();
        if (target == nullptr) {
            return false;
        }
        bool const counted = !head.indefinite;
        if (counted && !entries_.count(head.argument)) {
            return fail(parse_errc::entry_limit);
        }
        bool const map = head.kind == item_kind::map;
        if (!map || !tags.empty()) {
            interop::assign_descriptor(*target, map ? node_kind::mapping : node_kind::sequence,
                                       tag_qualifier(tags), {}, descriptor_);
        }
        frames_.push_back({target, map, counted});
        return true;
    }

    bool end_container() {
        auto& top = frames_.back();
        if (top.map && top.tree->children().empty() && payload_text(top.tree->payload()).empty()) {
            interop::assign_text(*top.tree, interop::mapping_descriptor);
        }
        frames_.pop_back();
        return true;
    }

    bool string(item_position position, item_head const& head, tag_list tags,
                std::string_view bytes) {
        bool const text = head.kind == item_kind::text_string;
        if (position == item_position::key) {
            return text ? key(interop::escaped(bytes, escaped_)) : typed_key(Names::binary, bytes);
        }
        auto* const target = next_target();
        if (target == nullptr) {
            return false;
        }
        if (text) {
            auto const name = text_type(head);
            if (name.empty()) {
                interop::assign_text(*target, interop::escaped(bytes, escaped_));
                return extensions(*target, tags);
            }
            interop::assign_text(*target, bytes);
            return type(*target, name) && extensions(*target, tags);
        }
        if (head.kind == item_kind::ext) {
            interop::assign_text(*target, bytes);
            return type(*target, Names::binary) && ext_type(*target, head.ext_type);
        }
        if (is_bignum(tags, bytes)) {
            big_integer_text(tags.back() == negative_bignum_tag, bytes, big_text_);
            interop::assign_text(*target, big_text_);
            return type(*target, Names::bignum) && extensions(*target, tags.first(tags.size() - 1));
        }
        interop::assign_text(*target, bytes);
        return type(*target, byte_string_type(head)) && extensions(*target, tags);
    }

    bool scalar(item_position position, item_head const& head, tag_list tags) {
        if (position == item_position::key) {
            return typed_key(Names::scalar_type(head),
                             scalar_text(head, integer_buffer_, float_buffer_));
        }
        auto* const target = next_target();
        if (target == nullptr) {
            return false;
        }
        interop::assign_text(*target, scalar_text(head, integer_buffer_, float_buffer_));
        return type(*target, Names::scalar_type(head)) && extensions(*target, tags);
    }

    parse_errc failure() const noexcept { return failure_; }

    Tree result() && { return std::move(root_); }

private:
    struct frame {
        Tree* tree;
        bool map;
        bool counted;
    };

    static std::string_view text_type(item_head const& head) noexcept {
        if constexpr (requires { Names::text_type(head); }) {
            return Names::text_type(head);
        } else {
            return {};
        }
    }

    static std::string_view byte_string_type(item_head const& head) noexcept {
        if constexpr (requires { Names::byte_string_type(head); }) {
            return Names::byte_string_type(head);
        } else {
            return Names::binary;
        }
    }

    static bool is_bignum(tag_list tags, std::string_view bytes) noexcept {
        if constexpr (Names::has_bignum) {
            return !tags.empty() &&
                   (tags.back() == positive_bignum_tag || tags.back() == negative_bignum_tag) &&
                   bytes.size() <= max_bignum_size;
        } else {
            return false;
        }
    }

    std::string_view tag_qualifier(tag_list tags) {
        qualifier_.clear();
        for (auto const tag : tags) {
            if (!qualifier_.empty()) {
                qualifier_ += tag_separator;
            }
            qualifier_ += integer_text({false, tag}, integer_buffer_);
        }
        return qualifier_;
    }

    bool type(Tree& tree, std::string_view name) {
        if (!entries_.count()) {
            return fail(parse_errc::entry_limit);
        }
        interop::add_attribute(tree, interop::type_key, name);
        return true;
    }

    bool extensions(Tree& tree, tag_list tags) {
        for (auto const tag : tags) {
            if (!entries_.count()) {
                return fail(parse_errc::entry_limit);
            }
            interop::add_attribute(tree, interop::extension_key,
                                   integer_text({false, tag}, integer_buffer_));
        }
        return true;
    }

    bool ext_type(Tree& tree, std::int8_t ext) {
        if (!entries_.count()) {
            return fail(parse_errc::entry_limit);
        }
        interop::add_attribute(tree, interop::extension_key,
                               integer_text(signed_integer::of(ext), integer_buffer_));
        return true;
    }

    bool typed_key(std::string_view type, std::string_view payload) {
        interop::format_typed_value(typed_key_, type, payload);
        return key(typed_key_);
    }

    bool key(std::string_view name) {
        auto& parent = frames_.back();
        if (!parent.counted && !entries_.count()) {
            return fail(parse_errc::entry_limit);
        }
        pending_ = &parent.tree->children().emplace_back(name).second;
        return true;
    }

    Tree* next_target() {
        if (pending_ != nullptr) {
            return std::exchange(pending_, nullptr);
        }
        auto& parent = frames_.back();
        if (!parent.counted && !entries_.count()) {
            fail(parse_errc::entry_limit);
            return nullptr;
        }
        return &parent.tree->children().emplace_back(std::string_view()).second;
    }

    bool fail(parse_errc errc) noexcept {
        failure_ = errc;
        return false;
    }

    Tree root_;
    entry_limit entries_;
    Tree* pending_;
    std::vector<frame> frames_;
    std::string escaped_;
    std::string qualifier_;
    std::string descriptor_;
    std::string typed_key_;
    std::string big_text_;
    integer_text_buffer integer_buffer_;
    float_text_buffer float_buffer_;
    parse_errc failure_ = parse_errc::entry_limit;
};

} // namespace bq::format::detail::binary
