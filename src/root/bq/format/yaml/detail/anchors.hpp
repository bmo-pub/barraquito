#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/detail/node_kind.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace bq::format::yaml::detail {

using bq::format::annotation::node_kind;

enum class merge_key_source_kind { none, mapping, sequence };

struct tree_size {
    std::size_t entries = 0;
    std::size_t height = 0;
};

struct every_key_is_a_level {
    constexpr bool operator()(std::string_view) const noexcept { return true; }
};

// Children whose Key fails `is_level` count as Entries but add no level.
template <class Tree, class IsLevel = every_key_is_a_level>
tree_size size_of(Tree const& tree, IsLevel is_level = {}) {
    tree_size size;
    for (auto const& [key, child] : tree.children()) {
        auto const below = size_of(child, is_level);
        size.entries += 1 + below.entries;
        if (is_level(std::string_view(key))) {
            size.height = std::max(size.height, 1 + below.height);
        }
    }
    return size;
}

inline bool exceeds_depth(std::size_t depth, std::size_t height, std::size_t max_depth) noexcept {
    return max_depth != 0 && height > max_depth - std::min(depth, max_depth);
}

template <class Tree, class... Args>
Tree using_allocator_of(Tree const& like, Args const&... args) {
    if constexpr (requires { like.get_allocator(); }) {
        return std::make_obj_using_allocator<Tree>(like.get_allocator(), args...);
    } else {
        return Tree(args...);
    }
}

template <class Tree>
struct anchored {
    Tree copy;
    node_kind kind;
    merge_key_source_kind merge_key_kind;
    tree_size size;
};

// Names are views that stay valid while the parse runs (into the text or the anchor scope).
template <class Tree>
class anchor_table {
public:
    explicit anchor_table(Tree const& like) : like_(using_allocator_of(like)) {}

    void define(std::string_view name, Tree const& node, node_kind kind,
                merge_key_source_kind merge_key_kind) {
        entries_.insert_or_assign(name, anchored<Tree>{using_allocator_of(like_, node), kind,
                                                       merge_key_kind, size_of(node)});
    }

    anchored<Tree> const* find(std::string_view name) const {
        auto const found = entries_.find(name);
        return found == entries_.end() ? nullptr : &found->second;
    }

private:
    Tree like_;
    std::unordered_map<std::string_view, anchored<Tree>> entries_;
};

struct ignore_moves {
    template <class Tree>
    void operator()(Tree const&, Tree const&) const noexcept {}
};

template <class Tree>
struct merge_key_source {
    std::size_t position;
    Tree const* mapping;
};

// Dereferencing rule 4: a written Key wins over a merged one; between merged Entries, the first
// wins. `moved(from, to)` is called for each written Entry's value, which gets a new address.
template <class Tree, class Moved = ignore_moves>
void apply_merge_keys(Tree& mapping, std::span<merge_key_source<Tree> const> sources,
                      Moved moved = {}) {
    auto written = std::move(mapping.children());
    auto& children = mapping.children();
    children.clear();
    std::unordered_set<std::string_view> present;
    for (auto const& [key, value] : written) {
        present.insert(std::string_view(key));
    }
    auto next = written.begin();
    std::size_t position = 0;
    auto const keep_written_until = [&](std::size_t end) {
        for (; position < end && next != written.end(); ++position, ++next) {
            auto& value = children.emplace_back(std::string_view(next->first)).second;
            value = std::move(next->second);
            moved(std::as_const(next->second), std::as_const(value));
        }
    };
    for (auto const& source : sources) {
        keep_written_until(source.position);
        for (auto const& [key, value] : source.mapping->children()) {
            if (present.insert(std::string_view(key)).second) {
                children.emplace_back(std::string_view(key)).second = value;
            }
        }
    }
    keep_written_until(static_cast<std::size_t>(-1));
}

} // namespace bq::format::yaml::detail
