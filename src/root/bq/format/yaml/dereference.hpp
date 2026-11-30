#pragma once

#include <bq/format/annotation.hpp>
#include <bq/format/detail/annotation.hpp>
#include <bq/format/detail/annotation_write.hpp>
#include <bq/format/detail/document.hpp>
#include <bq/format/yaml/detail/anchor_scope.hpp>
#include <bq/format/yaml/detail/anchors.hpp>
#include <bq/format/yaml/detail/names.hpp>
#include <bq/format/yaml/interop.hpp>
#include <bq/ordered_multimap.hpp>

#include <algorithm>
#include <cstddef>
#include <deque>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bq::format::yaml {

struct dereference_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

enum class dereference_errc {
    unknown_anchor,
    recursive_alias,
    unsupported_key,
    invalid_merge,
    depth_limit,
    entry_limit
};

// `tree` holds a copy of the failing Entry as its one Child: the alias or `$bq:<<` Entry that
// failed, or the Entry at which a limit failed. A failure at the root has an empty Key.
template <class Tree>
struct dereference_error {
    dereference_errc errc;
    Tree tree;

    friend bool operator==(dereference_error const&, dereference_error const&) = default;
};

} // namespace bq::format::yaml

namespace bq::format::yaml::detail {

template <class Children>
inline constexpr bool is_ordered_multimap = false;

template <class Key, class Mapped, class Hash, class KeyEqual, class Allocator,
          template <class, class> class OrderContainer, std::size_t IndexThreshold>
inline constexpr bool is_ordered_multimap<bq::detail::ordered::table<
    Key, Mapped, Hash, KeyEqual, Allocator, OrderContainer, IndexThreshold, false>> = true;

template <class Tree>
concept dereferenceable = format::detail::document<Tree> &&
                          is_ordered_multimap<typename std::remove_cvref_t<Tree>::children_type>;

namespace dereferencing {

namespace annotation = format::detail::interop;
using format::detail::payload_text;

struct is_level {
    constexpr bool operator()(std::string_view key) const noexcept {
        return !annotation::attribute_of(key).has_value();
    }
};

template <class Tree>
struct failure {
    bq::format::yaml::dereference_error<Tree> error;
};

template <class Tree>
void assign(Tree& tree, std::string_view text) {
    tree.payload().assign_range(std::as_bytes(std::span(text)));
}

// The side store holds inline merge values removed from the Document; anchors point into both.
template <class Tree>
class dereferencer {
public:
    dereferencer(Tree const& like, bq::format::yaml::dereference_options const& options)
        : like_(like), options_(options) {}

    void run(Tree& root) { value({}, root, 0); }

private:
    using errc = bq::format::yaml::dereference_errc;

    struct target {
        Tree const* node;
        std::optional<tree_size> size;
    };

    struct pending_merge_key {
        Tree* value;
        std::size_t position;
        Tree const* alias_target;
    };

    [[noreturn]] void fail(errc code, std::string_view key, Tree const& node) const {
        auto entry = using_allocator_of(like_);
        entry.children().emplace_back(key).second = node;
        throw failure<Tree>{{code, std::move(entry)}};
    }

    void count(std::size_t entries, std::string_view key, Tree const& node) {
        entries_ += entries;
        if (options_.max_entries != 0 && entries_ > options_.max_entries) {
            fail(errc::entry_limit, key, node);
        }
    }

    void check_depth(std::size_t levels, std::string_view key, Tree const& node) const {
        if (options_.max_depth != 0 && levels > options_.max_depth) {
            fail(errc::depth_limit, key, node);
        }
    }

    void entry(std::string_view key, Tree& node, std::size_t depth) {
        check_depth(depth, key, node);
        count(1, key, node);
        value(key, node, depth);
    }

    target& resolve(std::string_view name, std::string_view key, Tree const& node) {
        switch (scope_.resolve(name)) {
        case anchor_lookup::found:
            break;
        case anchor_lookup::unknown:
            fail(errc::unknown_anchor, key, node);
        case anchor_lookup::recursive:
            fail(errc::recursive_alias, key, node);
        }
        return anchors_.find(name)->second;
    }

    static tree_size size_of_target(target& found) {
        if (!found.size) {
            found.size = size_of(*found.node, is_level{});
        }
        return *found.size;
    }

    // An alias target copied at `depth`: its levels and Entries count against the limits.
    void expand(target& found, std::size_t depth, std::string_view key, Tree const& node) {
        auto const size = size_of_target(found);
        check_depth(depth + size.height, key, node);
        count(size.entries, key, node);
    }

    void define(std::string const& name, Tree const& node) {
        auto const defined = anchors_.insert_or_assign(name, target{&node, std::nullopt}).first;
        owners_.insert_or_assign(&node, std::string_view(defined->first));
    }

    void relocate(Tree const& from, Tree const& to) {
        auto const owner = owners_.find(&from);
        if (owner == owners_.end()) {
            return;
        }
        auto const name = owner->second;
        owners_.erase(owner);
        auto& found = anchors_.find(name)->second;
        if (found.node == &from) {
            found.node = &to;
            owners_.insert_or_assign(&to, name);
        }
    }

    static std::optional<std::string_view> alias_of(Tree const& node) {
        auto const payload = payload_text(node.payload());
        if (!std::ranges::empty(node.children()) || !annotation::is_alias(payload)) {
            return std::nullopt;
        }
        return annotation::alias_name(payload);
    }

    void value(std::string_view key, Tree& node, std::size_t depth) {
        if (auto const name = alias_of(node)) {
            auto& found = resolve(*name, key, node);
            expand(found, depth, key, node);
            node = *found.node;
            return;
        }
        switch (bq::format::annotation::kind(node)) {
        case node_kind::scalar:
            scalar(node);
            break;
        case node_kind::sequence:
        case node_kind::mapping:
            container(node, depth + 1);
            break;
        }
    }

    void scalar(Tree& node) {
        std::optional<std::string> anchor;
        if (auto const name = bq::format::yaml::anchor(node); !name.empty()) {
            anchor.emplace(name);
        }
        auto& children = node.children();
        for (auto it = children.begin(); it != children.end();) {
            if (std::string_view(it->first) == annotation::anchor_key) {
                it = children.erase(it);
            } else {
                count(1, it->first, it->second);
                ++it;
            }
        }
        if (anchor) {
            scope_.define(*anchor);
            define(*anchor, node);
        }
    }

    void container(Tree& node, std::size_t child_depth) {
        auto const kind = bq::format::annotation::kind(node);
        std::optional<std::string> tag;
        std::optional<std::string> anchor;
        auto const payload = payload_text(node.payload());
        if (payload.empty() || annotation::parse_descriptor(payload)) {
            tag.emplace(bq::format::annotation::qualifier(node));
        }
        auto const name = bq::format::yaml::anchor(node);
        scope_.open(name);
        if (!name.empty()) {
            anchor.emplace(name);
        }
        if (kind == node_kind::sequence) {
            for (auto& [element_key, element] : node.children()) {
                entry(element_key, element, child_depth);
            }
        } else {
            mapping(node, child_depth - 1);
        }
        (void)scope_.close();
        if (tag) {
            set_descriptor(node, kind, *tag);
        }
        if (anchor) {
            define(*anchor, node);
        }
    }

    void set_descriptor(Tree& node, node_kind kind, std::string_view tag) {
        if (kind == node_kind::mapping && tag.empty() && !std::ranges::empty(node.children())) {
            node.payload().clear();
            return;
        }
        annotation::format_descriptor(annotation_, kind, tag);
        assign(node, annotation_);
    }

    void mapping(Tree& node, std::size_t depth) {
        auto& children = node.children();
        std::vector<pending_merge_key> merge_keys;
        std::size_t kept = 0;
        for (auto it = children.begin(); it != children.end(); ++it) {
            if (std::string_view(it->first) == names::merge_key) {
                merge_keys.push_back(merge_key_value(it->second, depth, kept));
                continue;
            }
            if (annotation::is_alias(it->first)) {
                auto& found = resolve(annotation::alias_name(it->first), it->first, it->second);
                if (bq::format::annotation::kind(*found.node) != node_kind::scalar) {
                    fail(errc::unsupported_key, it->first, it->second);
                }
                children.rekey(it, payload_text(found.node->payload()));
            }
            entry(it->first, it->second, depth + 1);
            ++kept;
        }
        if (!merge_keys.empty()) {
            rebuild_with_merge_keys(node, merge_keys);
        }
    }

    static bool is_merge_key_source(Tree const& tree) {
        switch (bq::format::annotation::kind(tree)) {
        case node_kind::mapping:
            return true;
        case node_kind::sequence:
            return std::ranges::all_of(tree.children(), [](auto const& element) {
                return bq::format::annotation::kind(element.second) == node_kind::mapping;
            });
        case node_kind::scalar:
            return false;
        }
        return false;
    }

    // Merged Entries land at `mapping_depth` + 1, so the merge value's own level and the
    // elements of a merged sequence are not counted as levels.
    pending_merge_key merge_key_value(Tree& node, std::size_t mapping_depth, std::size_t position) {
        auto const key = names::merge_key;
        if (auto const name = alias_of(node)) {
            auto& found = resolve(*name, key, node);
            if (!is_merge_key_source(*found.node)) {
                fail(errc::invalid_merge, key, node);
            }
            auto const size = size_of_target(found);
            bool const sequence = bq::format::annotation::kind(*found.node) == node_kind::sequence;
            if (size.height != 0) {
                check_depth(mapping_depth + size.height - (sequence ? 1 : 0), key, node);
            }
            count(size.entries - (sequence ? std::ranges::size(found.node->children()) : 0), key,
                  node);
            return {&node, position, found.node};
        }
        auto const kind = bq::format::annotation::kind(node);
        if (kind == node_kind::scalar) {
            fail(errc::invalid_merge, key, node);
        }
        container(node, kind == node_kind::sequence ? mapping_depth : mapping_depth + 1);
        if (!is_merge_key_source(node)) {
            fail(errc::invalid_merge, key, node);
        }
        return {&node, position, nullptr};
    }

    void rebuild_with_merge_keys(Tree& node, std::span<pending_merge_key const> merge_keys) {
        auto& children = node.children();
        std::unordered_set<Tree const*> written;
        for (auto const& [key, child] : children) {
            written.insert(&child);
        }
        std::vector<merge_key_source<Tree>> sources;
        for (auto const& pending : merge_keys) {
            Tree const* source = pending.alias_target;
            if (source == nullptr) {
                auto const& stored = side_.emplace_back(std::move(*pending.value));
                relocate(*pending.value, stored);
                source = &stored;
            } else if (written.contains(source)) {
                // The merge rebuild moves this Entry's value before it copies the sources.
                source = &side_.emplace_back(*source);
            }
            if (bq::format::annotation::kind(*source) == node_kind::mapping) {
                sources.push_back({pending.position, source});
            } else {
                for (auto const& [ignored, element] : source->children()) {
                    sources.push_back({pending.position, &element});
                }
            }
        }
        for (auto it = children.begin(); it != children.end();) {
            it = std::string_view(it->first) == names::merge_key ? children.erase(it)
                                                                 : std::next(it);
        }
        apply_merge_keys(node, std::span<merge_key_source<Tree> const>(sources),
                         [this](Tree const& from, Tree const& to) { relocate(from, to); });
    }

    Tree const& like_;
    bq::format::yaml::dereference_options options_;
    anchor_scope scope_;
    std::unordered_map<std::string, target, transparent_string_hash, std::equal_to<>> anchors_;
    std::unordered_map<Tree const*, std::string_view> owners_;
    std::deque<Tree> side_;
    std::string annotation_;
    std::size_t entries_ = 0;
};

} // namespace dereferencing

} // namespace bq::format::yaml::detail

namespace bq::format::yaml {

// Works in place: pass a copy to keep the caller's Document on error.
template <bq::format::yaml::detail::dereferenceable Tree>
auto dereference(Tree tree, dereference_options const& options = {})
    -> std::expected<Tree, dereference_error<Tree>> {
    using namespace bq::format::yaml::detail::dereferencing;
    try {
        dereferencer<Tree>(tree, options).run(tree);
    } catch (failure<Tree>& failed) {
        return std::unexpected(std::move(failed.error));
    }
    return tree;
}

} // namespace bq::format::yaml
