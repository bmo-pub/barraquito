#pragma once

#include <cstddef>
#include <unordered_map>

namespace bq::format::toml::detail {

enum class node_kind {
    root,
    implicit_table,
    header_table,
    dotted_table,
    inline_table,
    array_of_tables,
    array
};

constexpr bool is_array(node_kind kind) noexcept {
    return kind == node_kind::array || kind == node_kind::array_of_tables;
}

constexpr bool is_table(node_kind kind) noexcept {
    return !is_array(kind);
}

constexpr bool header_can_pass_through(node_kind kind) noexcept {
    return kind == node_kind::implicit_table || kind == node_kind::header_table ||
           kind == node_kind::dotted_table || kind == node_kind::array_of_tables;
}

constexpr bool header_can_define(node_kind kind) noexcept {
    return kind == node_kind::implicit_table;
}

constexpr bool dotted_key_can_enter(node_kind kind) noexcept {
    return kind == node_kind::implicit_table || kind == node_kind::dotted_table;
}

struct node_state {
    node_kind kind;
    std::size_t creation_order = 0;
    bool has_pairs = false;
};

// ADR 0023: the parser's side map. It holds every table and array; a node that is not in it is a
// scalar leaf.
template <class Tree>
class node_states {
public:
    node_state& add(Tree& tree, node_kind kind) {
        auto const creation_order = is_table(kind) ? tables_++ : 0;
        return states_.insert_or_assign(&tree, node_state{kind, creation_order}).first->second;
    }

    node_state* find(Tree& tree) noexcept {
        auto const found = states_.find(&tree);
        return found == states_.end() ? nullptr : &found->second;
    }

    node_state const* find(Tree& tree) const noexcept {
        auto const found = states_.find(&tree);
        return found == states_.end() ? nullptr : &found->second;
    }

    template <class Visit>
    void each(Visit visit) const {
        for (auto const& [tree, state] : states_) {
            visit(*tree, state);
        }
    }

private:
    std::unordered_map<Tree*, node_state> states_;
    std::size_t tables_ = 0;
};

} // namespace bq::format::toml::detail
