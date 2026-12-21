#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/functional.hpp>
#include <bq/segment/any.hpp>
#include <bq/segment/create.hpp>
#include <bq/segment/locator.hpp>
#include <bq/segment/nth.hpp>
#include <bq/segment/single.hpp>
#include <bq/tree.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bq::traversal {

enum class pre_result { next, prune, halt };

enum class post_result { next, halt };

template <class Tree>
class context;

} // namespace bq::traversal

namespace bq::detail::traversal {

template <class Tree>
inline constexpr bool keyed = map_like<std::remove_const_t<children_of<Tree>>>;

template <class Tree>
struct key_of {
    using type = no_key;
};

template <class Tree>
    requires keyed<Tree>
struct key_of<Tree> {
    using type = std::remove_const_t<children_of<Tree>>::key_type;
};

template <class Tree>
struct path_segment {};

template <class Tree>
    requires keyed<Tree> && nth_key_lookup<children_of<Tree>, typename key_of<Tree>::type>
struct path_segment<Tree> {
    using type = nth_key_segment<typename key_of<Tree>::type>;
};

template <class Tree>
    requires keyed<Tree> && (!nth_key_lookup<children_of<Tree>, typename key_of<Tree>::type>) &&
             unique_keys<std::remove_const_t<children_of<Tree>>> &&
             equal_range_lookup<children_of<Tree>, typename key_of<Tree>::type>
struct path_segment<Tree> {
    using type = single_segment<typename key_of<Tree>::type>;
};

template <class Tree>
    requires(!keyed<Tree>) && std::ranges::random_access_range<children_of<Tree>> &&
            std::ranges::sized_range<children_of<Tree>>
struct path_segment<Tree> {
    using type = nth_segment;
};

template <class Tree>
concept locator_tree =
    keyed<Tree> && requires { typename key_of<Tree>::type::value_type; } &&
    locator_forest<std::remove_const_t<children_of<Tree>>, typename key_of<Tree>::type::value_type>;

template <class CharT>
void append_ordinal(std::basic_string<CharT>& text, std::ptrdiff_t ordinal) {
    auto const first = text.size();
    do {
        text += static_cast<CharT>(CharT('0') + ordinal % 10);
        ordinal /= 10;
    } while (ordinal != 0);
    std::ranges::reverse(text.begin() + static_cast<std::ptrdiff_t>(first), text.end());
}

template <class Tree>
using walk_tree_t = std::conditional_t<std::is_const_v<std::remove_reference_t<Tree>> ||
                                           read_only_children<children_of<Tree>>,
                                       tree_base_t<Tree> const, tree_base_t<Tree>>;

template <class Tree>
concept walkable = requires { typename tree_base_t<Tree>; };

template <class F, class Context, class Result>
concept callback =
    std::invocable<F&, Context const&> &&
    (std::is_void_v<std::invoke_result_t<F&, Context const&>> ||
     std::same_as<std::remove_cvref_t<std::invoke_result_t<F&, Context const&>>, Result>);

template <class Result, class F, class Context>
constexpr Result call(F& f, Context const& node) {
    if constexpr (std::is_void_v<std::invoke_result_t<F&, Context const&>>) {
        std::invoke(f, node);
        return Result::next;
    } else {
        return std::invoke(f, node);
    }
}

struct walker {
    template <class T, class Pre, class Post>
    static auto* run(T& root, Pre& pre, Post& post) {
        using tree_type = walk_tree_t<T>;
        bq::traversal::context<tree_type> const node(static_cast<tree_type&>(root));
        return walk(node, pre, post);
    }

    template <class Tree, class Pre, class Post>
    static Tree* walk(bq::traversal::context<Tree> const& node, Pre& pre, Post& post) {
        auto const action = call<bq::traversal::pre_result>(pre, node);
        if (action == bq::traversal::pre_result::halt) {
            return node.tree_;
        }
        if (action == bq::traversal::pre_result::next) {
            auto& children = node.tree_->children();
            std::size_t index = 0;
            for (auto it = std::ranges::begin(children); it != std::ranges::end(children);
                 ++it, ++index) {
                bq::traversal::context<Tree> const child(it, node, index);
                if (auto* const hit = walk(child, pre, post)) {
                    return hit;
                }
            }
        }
        if (call<bq::traversal::post_result>(post, node) == bq::traversal::post_result::halt) {
            return node.tree_;
        }
        return nullptr;
    }
};

template <class Segment, class Children>
inline constexpr bool walk_segment_resolves_in = bq::detail::selects_in<Segment, Children>;

template <class... Alternatives, class Children>
inline constexpr bool walk_segment_resolves_in<std::variant<Alternatives...>, Children> =
    ((bq::detail::selects_in<Alternatives, Children> ||
      bq::detail::is_creating_segment<Alternatives>) &&
     ...);

template <class Segment, class Children>
inline constexpr bool walk_segment_subscripts_in = true;

template <class... Alternatives, class Children>
inline constexpr bool walk_segment_subscripts_in<std::variant<Alternatives...>, Children> =
    (bq::detail::subscripts_in<Alternatives, Children> && ...);

template <class Segment, class Visit>
constexpr bool visit_walk_segment(Segment const& segment, std::size_t level, std::size_t next,
                                  Visit& visit) {
    return visit(segment, level, next);
}

template <class... Alternatives, class Visit>
constexpr bool visit_walk_segment(std::variant<Alternatives...> const& segment, std::size_t level,
                                  std::size_t next, Visit& visit) {
    return std::visit(
        [&](auto const& alternative) -> bool { return visit(alternative, level, next); }, segment);
}

} // namespace bq::detail::traversal

namespace bq::traversal {

template <class Segment>
class walk_path : public bq::detail::segment_base {
public:
    explicit walk_path(std::vector<Segment> segments) noexcept : segments_(std::move(segments)) {}

private:
    friend struct bq::detail::segment_access;

    template <class, class Children>
    static constexpr bool resolves_in =
        bq::detail::traversal::walk_segment_resolves_in<Segment, Children>;

    template <class Visit>
    constexpr bool for_each_component(std::size_t offset, Visit&& visit) const {
        for (auto level = offset; level < segments_.size(); ++level) {
            auto const next = level + 1 == segments_.size() ? bq::detail::no_component : level + 1;
            if (!bq::detail::traversal::visit_walk_segment(segments_[level], level, next, visit)) {
                return false;
            }
        }
        return true;
    }

    static constexpr std::size_t depth_at(std::size_t offset) noexcept { return offset; }

    constexpr std::size_t length() const noexcept { return segments_.size(); }

    std::vector<Segment> segments_;
};

template <class Tree>
class context {
public:
    using tree_type = Tree;
    using key_type = bq::detail::traversal::key_of<Tree>::type;

    context(context const&) = delete;
    context& operator=(context const&) = delete;

    [[nodiscard]] Tree& tree() const noexcept { return *tree_; }

    [[nodiscard]] key_type const* key() const noexcept
        requires bq::detail::traversal::keyed<Tree>
    {
        return key_;
    }

    [[nodiscard]] std::size_t depth() const noexcept { return depth_; }

    [[nodiscard]] context const* parent() const noexcept { return parent_; }

    [[nodiscard]] std::size_t index() const noexcept { return index_; }

    [[nodiscard]] auto to_path() const
        requires requires { typename bq::detail::traversal::path_segment<Tree>::type; }
    {
        using segment_type = bq::detail::traversal::path_segment<Tree>::type;
        std::vector<segment_type> segments;
        segments.reserve(depth_);
        for (auto const* at = this; at->parent_; at = at->parent_) {
            segments.push_back(at->segment());
        }
        std::ranges::reverse(segments);
        return walk_path<segment_type>(std::move(segments));
    }

    [[nodiscard]] auto to_locator(bool shortest = false) const
        requires bq::detail::traversal::locator_tree<Tree>
    {
        using char_type = key_type::value_type;
        std::basic_string<char_type> text;
        append_locator(text, shortest);
        return text;
    }

    operator Tree&() const noexcept { return *tree_; }

private:
    friend struct bq::detail::traversal::walker;

    explicit context(Tree& root) noexcept : tree_(std::addressof(root)) {}

    template <class Iterator>
    context(Iterator it, context const& parent, std::size_t index) noexcept
        : tree_(std::addressof(bq::detail::entry_tree<Tree>(it))), parent_(&parent),
          depth_(parent.depth_ + 1), index_(index) {
        if constexpr (bq::detail::traversal::keyed<Tree>) {
            key_ = std::addressof((*it).first);
        }
    }

    auto segment() const {
        using segment_type = bq::detail::traversal::path_segment<Tree>::type;
        if constexpr (std::same_as<segment_type, nth_segment>) {
            return nth_segment(static_cast<std::ptrdiff_t>(index_));
        } else if constexpr (std::same_as<segment_type, nth_key_segment<key_type>>) {
            return segment_type(*key_, ordinal());
        } else {
            return segment_type(*key_);
        }
    }

    template <class CharT>
    void append_locator(std::basic_string<CharT>& text, bool shortest) const {
        if (!parent_) {
            return;
        }
        if (parent_->parent_) {
            parent_->append_locator(text, shortest);
            text += CharT('/');
        }
        bq::detail::append_escaped_key(text, *key_);
        if (shortest && key_is_unique()) {
            return;
        }
        text += CharT('#');
        bq::detail::traversal::append_ordinal(text, ordinal());
    }

    bool key_is_unique() const {
        auto const same_key = std::as_const(parent_->tree_->children()).equal_range(*key_);
        return std::ranges::next(std::ranges::begin(same_key)) == std::ranges::end(same_key);
    }

    std::ptrdiff_t ordinal() const {
        auto const& siblings = parent_->tree_->children();
        auto const equal = [&] {
            if constexpr (requires { siblings.key_eq(); }) {
                return siblings.key_eq();
            } else {
                return std::ranges::equal_to{};
            }
        }();
        std::ptrdiff_t ordinal = 0;
        auto it = std::ranges::begin(siblings);
        for (std::size_t position = 0; position < index_; ++position, ++it) {
            if (equal((*it).first, *key_)) {
                ++ordinal;
            }
        }
        return ordinal;
    }

    Tree* tree_;
    [[no_unique_address]] std::conditional_t<bq::detail::traversal::keyed<Tree>, key_type const*,
                                             bq::detail::no_key> key_{};
    context const* parent_ = nullptr;
    std::size_t depth_ = 0;
    std::size_t index_ = 0;
};

template <class T, class Pre>
    requires bq::detail::traversal::walkable<T> &&
             bq::detail::traversal::callback<Pre, context<bq::detail::traversal::walk_tree_t<T>>,
                                             pre_result>
bq::detail::traversal::walk_tree_t<T>* pre(T& root, Pre&& f) {
    return bq::detail::traversal::walker::run(root, f, noop);
}

template <class T, class Post>
    requires bq::detail::traversal::walkable<T> &&
             bq::detail::traversal::callback<Post, context<bq::detail::traversal::walk_tree_t<T>>,
                                             post_result>
bq::detail::traversal::walk_tree_t<T>* post(T& root, Post&& g) {
    return bq::detail::traversal::walker::run(root, noop, g);
}

template <class T, class Pre, class Post>
    requires bq::detail::traversal::walkable<T> &&
             bq::detail::traversal::callback<Pre, context<bq::detail::traversal::walk_tree_t<T>>,
                                             pre_result> &&
             bq::detail::traversal::callback<Post, context<bq::detail::traversal::walk_tree_t<T>>,
                                             post_result>
bq::detail::traversal::walk_tree_t<T>* pre_post(T& root, Pre&& f, Post&& g) {
    return bq::detail::traversal::walker::run(root, f, g);
}

template <class T, class Pre>
    requires(!std::is_lvalue_reference_v<T>) && bq::detail::traversal::walkable<T>
void pre(T&&, Pre&&) = delete;

template <class T, class Post>
    requires(!std::is_lvalue_reference_v<T>) && bq::detail::traversal::walkable<T>
void post(T&&, Post&&) = delete;

template <class T, class Pre, class Post>
    requires(!std::is_lvalue_reference_v<T>) && bq::detail::traversal::walkable<T>
void pre_post(T&&, Pre&&, Post&&) = delete;

} // namespace bq::traversal

namespace bq::detail {

template <class Segment, class Children>
inline constexpr bool segment_subscripts_in<bq::traversal::walk_path<Segment>, Children> =
    resolves_in<bq::traversal::walk_path<Segment>, Children> &&
    traversal::walk_segment_subscripts_in<Segment, Children>;

} // namespace bq::detail

namespace bq {

template <class Key>
using dynamic_segment =
    std::variant<single_segment<Key>, any_segment<Key>, nth_segment, nth_key_segment<Key>,
                 append_segment<Key>, append_segment<>, prepend_segment<Key>, prepend_segment<>>;

template <class Key>
using dynamic_path = traversal::walk_path<dynamic_segment<Key>>;

} // namespace bq
