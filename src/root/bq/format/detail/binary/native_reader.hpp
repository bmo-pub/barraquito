#pragma once

#include <bq/format/detail/binary/item_head.hpp>
#include <bq/format/detail/binary/number.hpp>
#include <bq/format/detail/binary/parser.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/marker_fitter.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::detail::binary {

// ADR 0018: the Native Profile reader.
template <document Tree>
class native_reader {
public:
    native_reader(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(target{&root_}) {}

    bool begin_container(item_head const& head, tag_list) {
        auto const value = next_target();
        if (!value) {
            return false;
        }
        bool const counted = !head.indefinite;
        if (counted && !entries_.count(head.argument)) {
            return false;
        }
        frames_.push_back({value->tree, value->role, head.kind == item_kind::map, counted});
        return true;
    }

    bool end_container() {
        auto& top = frames_.back();
        auto const value = top.map ? top.fitter.fit(*top.tree) : top.fitter.sequence_value();
        auto const role = top.role;
        frames_.pop_back();
        record(role, value);
        return true;
    }

    bool string(item_position position, item_head const& head, tag_list, std::string_view bytes) {
        bool const text = head.kind == item_kind::text_string;
        if (position == item_position::key) {
            return key(text ? keys_.map(bytes)
                            : native::mapped_key{bytes, native::marker::none, true});
        }
        auto const value = next_target();
        if (!value) {
            return false;
        }
        value->tree->payload().assign_range(std::as_bytes(std::span(bytes)));
        record(value->role, text ? native::value_kind::string : native::value_kind::payload);
        return true;
    }

    bool scalar(item_position position, item_head const& head, tag_list) {
        auto const text = scalar_text(head, integer_buffer_, float_buffer_);
        if (position == item_position::key) {
            return key({text});
        }
        auto const value = next_target();
        if (!value) {
            return false;
        }
        value->tree->payload().assign_range(std::as_bytes(std::span(text)));
        record(value->role, native::value_kind::string);
        return true;
    }

    parse_errc failure() const noexcept { return parse_errc::entry_limit; }

    Tree result() && { return std::move(root_); }

private:
    struct target {
        Tree* tree;
        native::marker role = native::marker::none;
    };

    struct frame {
        Tree* tree;
        native::marker role;
        bool map;
        bool counted;
        native::marker_fitter fitter{};
    };

    bool key(native::mapped_key const& mapped) {
        auto& parent = frames_.back();
        if (!parent.counted && !entries_.count()) {
            return false;
        }
        parent.fitter.add_member(mapped, parent.tree->children().size());
        auto& [key, child] = parent.tree->children().emplace_back(mapped.key);
        pending_ = target{&child, mapped.role};
        return true;
    }

    std::optional<target> next_target() {
        if (pending_) {
            return std::exchange(pending_, std::nullopt);
        }
        auto& parent = frames_.back();
        if (!parent.counted && !entries_.count()) {
            return std::nullopt;
        }
        auto& [key, child] = parent.tree->children().emplace_back(std::string_view());
        return target{&child};
    }

    void record(native::marker role, native::value_kind value) {
        if (!frames_.empty()) {
            frames_.back().fitter.record(role, value);
        }
    }

    Tree root_;
    entry_limit entries_;
    std::optional<target> pending_;
    std::vector<frame> frames_;
    native::key_mapper keys_;
    integer_text_buffer integer_buffer_;
    float_text_buffer float_buffer_;
};

} // namespace bq::format::detail::binary
