#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/limits.hpp>
#include <bq/format/toml/detail/lexer.hpp>
#include <bq/format/toml/detail/table_state.hpp>
#include <bq/format/toml/error.hpp>

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bq::format::toml::detail {

template <class Children>
auto find_child(Children& children, std::string_view key) {
    if constexpr (requires { children.find(key); }) {
        return children.find(key);
    } else {
        return children.find(typename Children::key_type(key));
    }
}

// ADR 0023: one recursive-descent parser that inserts straight into the Document through a
// Profile policy.
template <class Policy, format::detail::document Tree>
class parser {
public:
    parser(std::string_view input, std::size_t at, std::size_t max_depth, std::size_t max_entries,
           Tree& root, Policy& policy)
        : lexer_(input, at), root_(root), policy_(policy), depth_(max_depth),
          entries_(max_entries) {}

    bool parse() {
        table_ = {&root_, states_.add(root_, node_kind::root).creation_order};
        (void)depth_.enter();
        while (true) {
            lexer_.skip_whitespace();
            if (lexer_.at_end()) {
                return true;
            }
            if (lexer_.newline()) {
                continue;
            }
            bool const parsed = lexer_.peek() == '#'   ? lexer_.comment()
                                : lexer_.peek() == '[' ? header() && lexer_.line_end()
                                                       : key_value(table_) && lexer_.line_end();
            if (!parsed) {
                return false;
            }
        }
    }

    failure first_failure() const noexcept { return *lexer_.first_failure(); }

    node_states<Tree> const& states() const noexcept { return states_; }

private:
    using read_errc = bq::format::toml::read_errc;

    struct table_ref {
        Tree* tree;
        std::size_t creation_order;
    };

    struct path_segment {
        std::string name;
        std::size_t offset;
    };

    struct child_ref {
        Tree* tree;
        bool added;
    };

    bool key_value(table_ref table) {
        auto const start = lexer_.offset();
        if (!key_path()) {
            return false;
        }
        lexer_.skip_whitespace();
        if (!lexer_.expect('=')) {
            return false;
        }
        lexer_.skip_whitespace();
        if (auto* const state = states_.find(*table.tree)) {
            state->has_pairs = true;
        }
        auto const depth = depth_.depth();
        for (std::size_t i = 0; i + 1 < path_.size(); ++i) {
            if (!dotted_table(table, path_[i], start)) {
                return false;
            }
        }
        auto const child = child_of(table, path_.back().name, start);
        if (!child.tree) {
            return false;
        }
        if (!child.added) {
            return lexer_.fail(read_errc::redefinition, start);
        }
        if (!value(*child.tree)) {
            return false;
        }
        while (depth_.depth() > depth) {
            depth_.leave();
        }
        return true;
    }

    bool key_path() {
        path_.clear();
        while (true) {
            lexer_.skip_whitespace();
            auto const offset = lexer_.offset();
            if (!lexer_.simple_key(key_)) {
                return false;
            }
            path_.push_back({key_, offset});
            lexer_.skip_whitespace();
            if (!lexer_.consume('.')) {
                return true;
            }
        }
    }

    // The existing Child named `name`, or a new one. `tree` is null on failure.
    child_ref child_of(table_ref table, std::string_view name, std::size_t at) {
        auto const mapped = policy_.map_key(name);
        auto& children = table.tree->children();
        if (auto const found = find_child(children, mapped.key); found != children.end()) {
            return {&found->second, false};
        }
        if (!entries_.count()) {
            lexer_.fail(read_errc::entry_limit, at);
            return {nullptr, true};
        }
        auto const index = children.size();
        auto& child = children.emplace_back(mapped.key).second;
        policy_.member_added(*table.tree, table.creation_order, mapped, index);
        return {&child, true};
    }

    table_ref add_table(Tree& tree, node_kind kind) {
        return {&tree, states_.add(tree, kind).creation_order};
    }

    bool dotted_table(table_ref& table, path_segment const& segment, std::size_t start) {
        if (!enter(segment.offset)) {
            return false;
        }
        auto const child = child_of(table, segment.name, segment.offset);
        if (!child.tree) {
            return false;
        }
        if (child.added) {
            table = add_table(*child.tree, node_kind::dotted_table);
            return true;
        }
        auto* const state = states_.find(*child.tree);
        if (!state || !dotted_key_can_enter(state->kind)) {
            return lexer_.fail(read_errc::redefinition, start);
        }
        state->kind = node_kind::dotted_table;
        table = {child.tree, state->creation_order};
        return true;
    }

    bool value(Tree& target) {
        if (lexer_.at_end()) {
            return lexer_.fail_here();
        }
        switch (lexer_.peek()) {
        case '"':
        case '\'':
            if (!lexer_.string_value(text_)) {
                return false;
            }
            policy_.string(target, text_);
            return true;
        case '[':
            return array(target);
        case '{':
            return inline_table(target);
        default:
            break;
        }
        auto const start = lexer_.offset();
        auto const token = lexer_.token();
        if (!token) {
            return false;
        }
        if (!entries_.count(Policy::token_attributes)) {
            return lexer_.fail(read_errc::entry_limit, start);
        }
        policy_.token(target, *token);
        return true;
    }

    bool enter(std::size_t at) { return depth_.enter() || lexer_.fail(read_errc::depth_limit, at); }

    bool array(Tree& target) {
        if (!enter(lexer_.offset())) {
            return false;
        }
        states_.add(target, node_kind::array);
        (void)lexer_.consume('[');
        while (true) {
            if (!lexer_.blank_space()) {
                return false;
            }
            if (lexer_.consume(']')) {
                break;
            }
            if (!entries_.count()) {
                return lexer_.fail(read_errc::entry_limit, lexer_.offset());
            }
            if (!value(target.children().emplace_back(std::string_view()).second) ||
                !lexer_.blank_space()) {
                return false;
            }
            if (!lexer_.consume(',')) {
                if (!lexer_.expect(']')) {
                    return false;
                }
                break;
            }
        }
        depth_.leave();
        return true;
    }

    bool inline_table(Tree& target) {
        if (!enter(lexer_.offset())) {
            return false;
        }
        auto const table = add_table(target, node_kind::inline_table);
        (void)lexer_.consume('{');
        while (true) {
            if (!lexer_.blank_space()) {
                return false;
            }
            if (lexer_.consume('}')) {
                break;
            }
            if (!key_value(table) || !lexer_.blank_space()) {
                return false;
            }
            if (!lexer_.consume(',')) {
                if (!lexer_.expect('}')) {
                    return false;
                }
                break;
            }
        }
        depth_.leave();
        return true;
    }

    bool header() {
        auto const start = lexer_.offset();
        (void)lexer_.consume('[');
        bool const array = lexer_.consume('[');
        return key_path() && lexer_.expect(']') && (!array || lexer_.expect(']')) &&
               open_table(start, array);
    }

    bool open_table(std::size_t start, bool array) {
        while (depth_.depth() > 1) {
            depth_.leave();
        }
        table_ref table{&root_, 0};
        for (std::size_t i = 0; i < path_.size(); ++i) {
            bool const last = i + 1 == path_.size();
            auto const& segment = path_[i];
            if (!enter(segment.offset)) {
                return false;
            }
            auto const child = child_of(table, segment.name, segment.offset);
            if (!child.tree) {
                return false;
            }
            if (child.added) {
                if (last && array) {
                    states_.add(*child.tree, node_kind::array_of_tables);
                    if (!append_element(table, *child.tree, segment.offset)) {
                        return false;
                    }
                } else {
                    table = add_table(*child.tree,
                                      last ? node_kind::header_table : node_kind::implicit_table);
                }
                continue;
            }
            auto& existing = *child.tree;
            auto* const state = states_.find(existing);
            if (!state) {
                return lexer_.fail(read_errc::redefinition, start);
            }
            if (last && array) {
                if (state->kind != node_kind::array_of_tables ||
                    !append_element(table, existing, segment.offset)) {
                    return lexer_.fail(read_errc::redefinition, start);
                }
            } else if (last) {
                if (!header_can_define(state->kind)) {
                    return lexer_.fail(read_errc::redefinition, start);
                }
                state->kind = node_kind::header_table;
                table = {&existing, state->creation_order};
            } else if (state->kind == node_kind::array_of_tables) {
                if (!enter(segment.offset)) {
                    return false;
                }
                auto& element = std::prev(existing.children().end())->second;
                table = {&element, states_.find(element)->creation_order};
            } else if (header_can_pass_through(state->kind)) {
                table = {&existing, state->creation_order};
            } else {
                return lexer_.fail(read_errc::redefinition, start);
            }
        }
        table_ = table;
        return true;
    }

    bool append_element(table_ref& table, Tree& array, std::size_t at) {
        if (!enter(at)) {
            return false;
        }
        if (!entries_.count()) {
            return lexer_.fail(read_errc::entry_limit, at);
        }
        table = add_table(array.children().emplace_back(std::string_view()).second,
                          node_kind::header_table);
        return true;
    }

    lexer lexer_;
    Tree& root_;
    Policy& policy_;
    node_states<Tree> states_;
    format::detail::depth_limit depth_;
    format::detail::entry_limit entries_;
    table_ref table_{};
    std::string key_;
    std::string text_;
    std::vector<path_segment> path_;
};

} // namespace bq::format::toml::detail
