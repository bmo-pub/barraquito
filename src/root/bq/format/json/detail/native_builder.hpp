#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/detail/marker_fitter.hpp>
#include <bq/format/json/detail/token_kind.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::json::detail {

template <format::detail::document Tree>
class native_builder {
public:
    native_builder(Tree root, std::size_t max_entries)
        : root_(std::move(root)), entries_(max_entries), pending_(target{&root_}) {}

    bool begin_mapping() { return begin_container(); }

    bool member_name(std::string_view name) {
        if (!entries_.count()) {
            return false;
        }
        auto& parent = frames_.back();
        auto const mapped = keys_.map(name);
        parent.fitter.add_member(mapped, parent.tree->children().size());
        auto& [key, child] = parent.tree->children().emplace_back(mapped.key);
        pending_ = target{&child, mapped.role};
        return true;
    }

    bool end_mapping() {
        auto& mapping = frames_.back();
        return end_container(mapping.fitter.fit(*mapping.tree));
    }

    bool begin_sequence() { return begin_container(); }

    bool end_sequence() { return end_container(frames_.back().fitter.sequence_value()); }

    bool scalar(token_kind kind, std::string_view text) {
        auto const value = next_target();
        if (!value) {
            return false;
        }
        if (kind != token_kind::null) {
            value->tree->payload().assign_range(std::as_bytes(std::span(text)));
        }
        record(value->role, kind == token_kind::string ? format::detail::native::value_kind::string
                                                       : format::detail::native::value_kind::other);
        return true;
    }

    bool end_of_input() { return true; }

    Tree result() && { return std::move(root_); }

private:
    struct target {
        Tree* tree;
        format::detail::native::marker role = format::detail::native::marker::none;
    };

    struct frame {
        Tree* tree;
        format::detail::native::marker role;
        format::detail::native::marker_fitter fitter{};
    };

    std::optional<target> next_target() {
        if (pending_) {
            return std::exchange(pending_, std::nullopt);
        }
        if (!entries_.count()) {
            return std::nullopt;
        }
        auto& [key, child] = frames_.back().tree->children().emplace_back(std::string_view());
        return target{&child};
    }

    bool begin_container() {
        auto const value = next_target();
        if (!value) {
            return false;
        }
        frames_.push_back({value->tree, value->role});
        return true;
    }

    bool end_container(format::detail::native::value_kind value) {
        auto const role = frames_.back().role;
        frames_.pop_back();
        record(role, value);
        return true;
    }

    void record(format::detail::native::marker role, format::detail::native::value_kind value) {
        if (!frames_.empty()) {
            frames_.back().fitter.record(role, value);
        }
    }

    Tree root_;
    format::detail::entry_limit entries_;
    std::optional<target> pending_;
    std::vector<frame> frames_;
    format::detail::native::key_mapper keys_;
};

} // namespace bq::format::json::detail
