#pragma once

#include <bq/format/bson/detail/names.hpp>
#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/marker_fitter.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::bson::detail {

// ADR 0012, 0018: Native Documents from BSON elements; Markers fit as each document closes.
template <format::detail::document Tree>
class native_builder {
public:
    native_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries) {}

    bool begin_root() {
        frames_.push_back({&root_, format::detail::native::marker::none, false});
        return true;
    }

    bool begin_document(std::string_view key, bool array) {
        auto const added = add(key);
        if (!added) {
            return false;
        }
        frames_.push_back({added->tree, added->role, array});
        return true;
    }

    bool end_document() {
        auto& top = frames_.back();
        auto const value = top.array ? top.fitter.sequence_value() : top.fitter.fit(*top.tree);
        auto const role = top.role;
        frames_.pop_back();
        record(role, value);
        return true;
    }

    bool string(std::string_view key, element_type, std::string_view text) {
        return text_value(key, text);
    }

    bool fixed(std::string_view key, element_type type, std::string_view bytes) {
        if (type == element_type::timestamp) {
            timestamp_text const text(bytes);
            return pair(key, structural::time, text.time, structural::increment, text.increment);
        }
        return text_value(key, scalar_text(type, bytes, buffers_));
    }

    bool binary(std::string_view key, std::uint8_t, std::string_view bytes) {
        return value(key, bytes, format::detail::native::value_kind::payload);
    }

    bool empty(std::string_view key, element_type) { return text_value(key, {}); }

    bool regex(std::string_view key, std::string_view pattern, std::string_view options) {
        return pair(key, structural::pattern, pattern, structural::options, options);
    }

    bool raw(std::string_view key, element_type, std::string_view) { return text_value(key, {}); }

    Tree result() && { return std::move(root_); }

private:
    struct target {
        Tree* tree;
        format::detail::native::marker role = format::detail::native::marker::none;
    };

    struct frame {
        Tree* tree;
        format::detail::native::marker role;
        bool array;
        format::detail::native::marker_fitter fitter{};
    };

    std::optional<target> add(std::string_view key) {
        if (!entries_.count()) {
            return std::nullopt;
        }
        auto& parent = frames_.back();
        if (parent.array) {
            auto& [ignored, child] = parent.tree->children().emplace_back(std::string_view());
            return target{&child};
        }
        auto const mapped = keys_.map(key);
        parent.fitter.add_member(mapped, parent.tree->children().size());
        auto& [ignored, child] = parent.tree->children().emplace_back(mapped.key);
        return target{&child, mapped.role};
    }

    bool text_value(std::string_view key, std::string_view text) {
        return value(key, text, format::detail::native::value_kind::string);
    }

    bool value(std::string_view key, std::string_view bytes,
               format::detail::native::value_kind kind) {
        auto const added = add(key);
        if (!added) {
            return false;
        }
        added->tree->payload().assign_range(std::as_bytes(std::span(bytes)));
        record(added->role, kind);
        return true;
    }

    // Timestamp and regex: a mapping of two text members, without a Descriptor.
    bool pair(std::string_view key, std::string_view first_key, std::string_view first,
              std::string_view second_key, std::string_view second) {
        auto const added = add(key);
        if (!added || !entries_.count() || !entries_.count()) {
            return false;
        }
        auto& children = added->tree->children();
        for (auto const& [name, text] :
             {std::pair(first_key, first), std::pair(second_key, second)}) {
            children.emplace_back(name).second.payload().assign_range(
                std::as_bytes(std::span(text)));
        }
        record(added->role, format::detail::native::value_kind::other);
        return true;
    }

    void record(format::detail::native::marker role, format::detail::native::value_kind value) {
        if (!frames_.empty()) {
            frames_.back().fitter.record(role, value);
        }
    }

    Tree root_;
    format::detail::entry_limit entries_;
    std::vector<frame> frames_;
    format::detail::native::key_mapper keys_;
    text_buffers buffers_;
};

} // namespace bq::format::bson::detail
