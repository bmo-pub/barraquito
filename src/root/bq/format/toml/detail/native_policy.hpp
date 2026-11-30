#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/marker_fitter.hpp>
#include <bq/format/toml/detail/lexer.hpp>
#include <bq/format/toml/detail/table_state.hpp>

#include <algorithm>
#include <cstddef>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bq::format::toml::detail {

// ADR 0012: Markers are fitted after the parse, children before parents.
template <format::detail::document Tree>
class native_policy {
public:
    format::detail::native::mapped_key map_key(std::string_view name) { return keys_.map(name); }

    void member_added(Tree& table, std::size_t creation_order,
                      format::detail::native::mapped_key const& key, std::size_t index) {
        if (key.role == format::detail::native::marker::none && !key.binary) {
            return;
        }
        auto& fit = fits_.try_emplace(&table, creation_order).first->second;
        fit.fitter.add_member(key, index);
        if (key.role != format::detail::native::marker::none) {
            fit.roles.emplace_back(index, key.role);
        }
    }

    void string(Tree& leaf, std::string_view text) { assign(leaf, text); }

    static constexpr std::size_t token_attributes = 0;

    void token(Tree& leaf, scalar_token const& token) { assign(leaf, token.text); }

    void finish(node_states<Tree> const& states) {
        std::vector<std::pair<Tree*, table_fit*>> order;
        order.reserve(fits_.size());
        for (auto& [table, fit] : fits_) {
            order.emplace_back(table, &fit);
        }
        std::ranges::sort(order, std::ranges::greater(),
                          [](auto const& table) { return table.second->creation_order; });
        for (auto& [table, fit] : order) {
            std::size_t index = 0;
            for (auto& [key, child] : table->children()) {
                fit->fitter.record(fit->role_at(index++), value_of(child, states));
            }
            fit->value = fit->fitter.fit(*table);
        }
    }

private:
    using value_kind = format::detail::native::value_kind;

    struct table_fit {
        explicit table_fit(std::size_t creation_order) : creation_order(creation_order) {}

        format::detail::native::marker role_at(std::size_t index) const noexcept {
            auto const found = std::ranges::find(roles, index, &decltype(roles)::value_type::first);
            return found == roles.end() ? format::detail::native::marker::none : found->second;
        }

        std::size_t creation_order;
        format::detail::native::marker_fitter fitter;
        std::vector<std::pair<std::size_t, format::detail::native::marker>> roles;
        value_kind value = value_kind::other;
    };

    static void assign(Tree& leaf, std::string_view text) {
        leaf.payload().assign_range(std::as_bytes(std::span(text)));
    }

    value_kind table_value(Tree& table) const {
        auto const found = fits_.find(&table);
        return found == fits_.end() ? format::detail::native::mapping_value(table)
                                    : found->second.value;
    }

    // Spec: every scalar's Payload is its exact token, so a token fits like a string.
    value_kind value_of(Tree& node, node_states<Tree> const& states) const {
        auto const* state = states.find(node);
        if (!state) {
            return value_kind::string;
        }
        if (is_table(state->kind)) {
            return table_value(node);
        }
        bool const single_members = std::ranges::all_of(node.children(), [&](auto& element) {
            auto const* element_state = states.find(element.second);
            return element_state && is_table(element_state->kind) &&
                   table_value(element.second) == value_kind::single_member;
        });
        return single_members ? value_kind::sequence_of_single_members : value_kind::sequence;
    }

    format::detail::native::key_mapper keys_;
    std::unordered_map<Tree*, table_fit> fits_;
};

} // namespace bq::format::toml::detail
