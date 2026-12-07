#pragma once

#include <bq/allocator.hpp>
#include <bq/codec.hpp>
#include <bq/detail/codec.hpp>
#include <bq/detail/config.hpp>
#include <bq/detail/merge.hpp>
#include <bq/detail/resolve.hpp>

#include <concepts>
#include <cstddef>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq {

namespace detail {

template <class Tree>
using children_of = std::remove_reference_t<decltype(std::declval<Tree&>().children())>;

template <class Tree>
using payload_of = decltype(std::declval<Tree>().payload());

template <class Children>
concept read_only_children = std::is_const_v<
    std::remove_reference_t<std::iter_reference_t<std::ranges::iterator_t<Children&>>>>;

template <class P, class Tree>
concept path_for_tree = path_for<P, children_of<Tree>>;

template <class P, class Tree>
concept creating_path_for_tree = creating_path_for<P, children_of<Tree>>;

template <class Tree>
concept mutable_tree =
    !std::is_const_v<std::remove_reference_t<Tree>> && !read_only_children<children_of<Tree>>;

template <class P, class Tree>
concept subscript_path_for_tree =
    creating_path_for_tree<P, Tree> && mutable_tree<Tree> &&
    (empty_path<P> || std::default_initializable<std::remove_cvref_t<payload_of<Tree>>>);

template <class T>
inline constexpr bool is_optional = false;

template <class V>
inline constexpr bool is_optional<std::optional<V>> = true;

template <class Source, class Tree>
concept tree_pointer =
    std::is_pointer_v<std::remove_cvref_t<Source>> &&
    std::same_as<std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<Source>>>, Tree>;

template <class Source, class Tree>
concept conditional_source = is_optional<std::remove_cvref_t<Source>> || tree_pointer<Source, Tree>;

template <class Tree, conditional_source<Tree> Source>
constexpr decltype(auto) present_value(Source&& source) {
    if constexpr (tree_pointer<Source, Tree>) {
        return std::as_const(*source);
    } else if constexpr (is_reference_wrapper<typename std::remove_cvref_t<Source>::value_type>) {
        return source->get();
    } else {
        return *std::forward<Source>(source);
    }
}

template <class T>
T const& empty_instance() noexcept {
    static T const instance;
    return instance;
}

} // namespace detail

struct empty_t {
    explicit constexpr empty_t() = default;
};

inline constexpr empty_t empty{};

template <class Payload, template <class> class Children = std::vector>
    requires std::is_object_v<Payload>
class tree;

namespace detail {

template <class Payload, template <class> class Children>
tree<Payload, Children> const& tree_base(tree<Payload, Children> const&);

template <class Source>
using tree_base_t = std::remove_cvref_t<decltype(detail::tree_base(std::declval<Source const&>()))>;

template <class Source, class Tree>
concept other_tree =
    requires { typename tree_base_t<Source>; } && (!std::same_as<tree_base_t<Source>, Tree>);

template <class T, class Alloc, class Arg>
consteval bool constructs_using() {
    if constexpr (std::same_as<Alloc, void>) {
        return std::constructible_from<T, Arg>;
    } else if constexpr (std::uses_allocator_v<T, Alloc>) {
        return std::constructible_from<T, std::allocator_arg_t, Alloc const&, Arg> ||
               std::constructible_from<T, Arg, Alloc const&>;
    } else {
        return std::constructible_from<T, Arg>;
    }
}

template <class Children>
concept appendable_children =
    (map_like<Children> && requires(Children& children, typename Children::key_type&& key) {
        children.emplace_back(std::move(key));
    }) || (!map_like<Children> && requires(Children& children) { children.emplace_back(); });

template <class Tree, class Source, class Alloc = void>
concept converts_from =
    constructs_using<typename Tree::payload_type, Alloc,
                     typename tree_base_t<Source>::payload_type const&>() &&
    appendable_children<typename Tree::children_type> &&
    (map_like<typename Tree::children_type> ==
     map_like<typename tree_base_t<Source>::children_type>) &&
    (!map_like<typename Tree::children_type> ||
     constructs_using<typename Tree::children_type::key_type, Alloc,
                      typename tree_base_t<Source>::children_type::key_type const&>());

} // namespace detail

template <class Payload, template <class> class Children>
    requires std::is_object_v<Payload>
class tree {
public:
    using payload_type = Payload;
    using children_type = Children<tree>;

private:
    // The Tree that Resolution walks: `tree` with `Self`'s constness, and `const` for read-only
    // Children, whose Entries are `const`.
    template <class Self>
    using resolution_tree =
        std::conditional_t<std::is_const_v<std::remove_reference_t<Self>> ||
                               detail::read_only_children<detail::children_of<Self>>,
                           tree const, tree>;

    template <class Self>
    static constexpr resolution_tree<Self>& upcast(std::remove_reference_t<Self>& self) noexcept {
        return self;
    }

public:
    tree()
        requires std::default_initializable<Payload>
    = default;

    explicit tree(Payload payload) : payload_(std::move(payload)) {}

    tree(Payload payload, children_type children)
        : payload_(std::move(payload)), children_(std::move(children)) {}

    template <class Alloc>
        requires std::uses_allocator_v<children_type, Alloc>
    explicit tree(Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc)), children_(alloc) {}

    template <class Alloc>
        requires std::uses_allocator_v<children_type, Alloc>
    tree(Payload payload, Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc, std::move(payload))),
          children_(alloc) {}

    template <class Alloc>
        requires std::uses_allocator_v<children_type, Alloc>
    tree(Payload payload, children_type children, Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc, std::move(payload))),
          children_(std::move(children), alloc) {}

    tree(tree const&) = default;
    tree(tree&&) = default;

    template <class Alloc>
        requires std::uses_allocator_v<children_type, Alloc>
    tree(tree const& other, Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc, other.payload_)),
          children_(other.children_, alloc) {}

    template <class Alloc>
        requires std::uses_allocator_v<children_type, Alloc>
    tree(tree&& other, Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc, std::move(other.payload_))),
          children_(std::move(other.children_), alloc) {}

    template <class Source>
        requires detail::other_tree<Source, tree> && detail::converts_from<tree, Source>
    explicit tree(Source const& source) : payload_(source.payload()) {
        append_copies_of(source.children());
    }

    template <class Source, class Alloc>
        requires detail::other_tree<Source, tree> && detail::converts_from<tree, Source, Alloc> &&
                     std::uses_allocator_v<children_type, Alloc>
    tree(Source const& source, Alloc const& alloc)
        : payload_(std::make_obj_using_allocator<Payload>(alloc, source.payload())),
          children_(alloc) {
        append_copies_of(source.children());
    }

    tree& operator=(tree const&) = default;
    tree& operator=(tree&&) = default;
    ~tree() = default;

    template <class Self>
    [[nodiscard]] auto&& payload(this Self&& self) noexcept {
        return std::forward_like<Self>(self.payload_);
    }

    template <class Self>
    [[nodiscard]] auto&& children(this Self&& self) noexcept {
        return std::forward_like<Self>(self.children_);
    }

    template <class T, class Self>
        requires detail::decodable<Self, T>
    [[nodiscard]] decltype(auto) as(this Self&& self) {
        if (auto result = detail::decode<T>(std::forward<Self>(self))) {
            return detail::unwrap(*std::move(result));
        } else {
            throw conversion_error(result.error());
        }
    }

    template <class T, class Self>
        requires detail::decodable<Self, T>
    [[nodiscard]] auto as(this Self&& self, std::nullopt_t)
        -> std::optional<detail::decoded_t<Self, T>> {
        if (auto result = detail::decode<T>(std::forward<Self>(self))) {
            return *std::move(result);
        }
        return std::nullopt;
    }

    template <class T, class Self>
        requires detail::decodable<Self, T> &&
                 detail::is_reference_wrapper<detail::decoded_t<Self, T>>
    [[nodiscard]] auto as(this Self&& self, std::nullptr_t)
        -> std::add_pointer_t<detail::read_result_t<Self, T>> {
        if (auto result = detail::decode<T>(std::forward<Self>(self))) {
            return std::addressof(result->get());
        }
        return nullptr;
    }

    template <class T, class Self, class Fallback>
        requires detail::decodable<Self, T> &&
                 detail::fallback_for<Fallback, detail::read_result_t<Self, T>>
    [[nodiscard]] auto as(this Self&& self, Fallback&& fallback) -> detail::read_result_t<Self, T> {
        if (auto result = detail::decode<T>(std::forward<Self>(self))) {
            return detail::unwrap(*std::move(result));
        }
        return std::forward<Fallback>(fallback);
    }

    template <class T, class Self, detail::path_for_tree<Self> Path>
        requires detail::decodable<Self, T>
    [[nodiscard]] decltype(auto) as(this Self&& self, Path const& p) {
        return std::forward_like<Self>(self.at(p)).template as<T>();
    }

    template <class T, class Self, detail::path_for_tree<Self> Path, class Policy>
        requires(!detail::path_for_tree<std::remove_cvref_t<Policy>, Self>) &&
                requires(Self&& s, Policy&& q) {
                    std::forward<Self>(s).template as<T>(std::forward<Policy>(q));
                }
    [[nodiscard]] auto as(this Self&& self, Path const& p, Policy&& policy)
        -> decltype(std::forward<Self>(self).template as<T>(std::forward<Policy>(policy))) {
        if (auto const found = detail::resolve<detail::resolution_mode::read>(
                upcast<Self>(self), detail::segments_of(p))) {
            return std::forward_like<Self>(**found).template as<T>(std::forward<Policy>(policy));
        }
        return std::forward<Policy>(policy);
    }

    template <class Self, class Value>
        requires(!std::is_const_v<std::remove_reference_t<Self>>) && detail::encodable<tree, Value>
    auto&& put(this Self&& self, Value&& value) {
        if (auto const result =
                detail::encode(static_cast<tree&>(self), std::forward<Value>(value));
            !result) {
            throw conversion_error(result.error());
        }
        return std::forward<Self>(self);
    }

    template <class Self, detail::subscript_path_for_tree<Self> Path, class Value>
        requires detail::encodable<tree, Value>
    auto&& put(this Self&& self, Path const& p, Value&& value) {
        return std::forward<Self>(self)[p].put(std::forward<Value>(value));
    }

    template <class Self, detail::subscript_path_for_tree<Self> Path>
    auto&& operator()(this Self&& self, Path const& p) {
        self[p];
        return std::forward<Self>(self);
    }

    template <class Self, detail::subscript_path_for_tree<Self> Path, class Value>
        requires(!std::same_as<std::remove_cvref_t<Value>, tree>) &&
                (!detail::conditional_source<Value, tree>) && detail::encodable<tree, Value>
    auto&& operator()(this Self&& self, Path const& p, Value&& value) {
        self.put(p, std::forward<Value>(value));
        return std::forward<Self>(self);
    }

    template <class Self, detail::subscript_path_for_tree<Self> Path, class Replacement>
        requires std::same_as<std::remove_cvref_t<Replacement>, tree> &&
                 std::assignable_from<tree&, Replacement>
    auto&& operator()(this Self&& self, Path const& p, Replacement&& replacement) {
        self[p] = std::forward<Replacement>(replacement);
        return std::forward<Self>(self);
    }

    template <class Self, class Path, detail::conditional_source<tree> Source>
        requires requires(Self&& s, Path const& p, Source&& source) {
            std::forward<Self>(s)(p, detail::present_value<tree>(std::forward<Source>(source)));
        }
    auto&& operator()(this Self&& self, Path const& p, Source&& source) {
        if (source) {
            self(p, detail::present_value<tree>(std::forward<Source>(source)));
        }
        return std::forward<Self>(self);
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] auto&& at(this Self&& self, Path const& p) {
        auto const found = detail::resolve<detail::resolution_mode::read>(upcast<Self>(self),
                                                                          detail::segments_of(p));
        if (!found) {
            throw resolution_error(found.error());
        }
        return std::forward_like<Self>(**found);
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] resolution_tree<Self>* find(this Self&& self, Path const& p,
                                              resolution_tree<Self>* fallback = nullptr) {
        return detail::resolve<detail::resolution_mode::read>(upcast<Self>(self),
                                                              detail::segments_of(p))
            .value_or(fallback);
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] tree const* find(this Self const& self, Path const& p, empty_t) {
        return self.find(p, std::addressof(detail::empty_instance<tree>()));
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] auto& children(this Self& self, Path const& p) {
        return self.at(p).children();
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] children_type const& children(this Self const& self, Path const& p, empty_t) {
        return self.children(p, detail::empty_instance<children_type>());
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] children_type const& children(this Self const& self, Path const& p,
                                                children_type const& fallback) {
        auto const* const found = self.find(p);
        return found ? found->children() : fallback;
    }

    template <class Self, detail::path_for_tree<Self> Path>
    void children(this Self const&, Path const&, children_type const&&) = delete;

    template <class Self, detail::subscript_path_for_tree<Self> Path>
    auto&& operator[](this Self&& self, Path const& p) {
        return std::forward_like<Self>(
            *detail::resolve<detail::resolution_mode::create>(self, detail::segments_of(p)));
    }

    template <class Self, detail::path_for_tree<Self> Path>
        requires detail::mutable_tree<Self> && (!detail::empty_path<Path>)
    bool erase(this Self&& self, Path const& p) {
        return detail::resolve<detail::resolution_mode::erase>(self, detail::segments_of(p));
    }

    template <class Source>
        requires detail::mergeable_from<tree, Source>
    tree& merge(Source&& source) {
        detail::merge_into(*this, std::forward<Source>(source), 0);
        return *this;
    }

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    resolution_tree<Self>* find(this Self&&, Path const&,
                                resolution_tree<Self>* = nullptr) = delete;

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    tree const* find(this Self&&, Path const&, empty_t) = delete;

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    void children(this Self&&, Path const&) = delete;

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    void children(this Self&&, Path const&, empty_t) = delete;

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    void children(this Self&&, Path const&, children_type const&) = delete;

    [[nodiscard]] auto get_allocator() const
        requires requires(children_type const& children) { children.get_allocator(); }
    {
        return children_.get_allocator();
    }

    void swap(tree& other) noexcept(std::is_nothrow_swappable_v<Payload> &&
                                    std::is_nothrow_swappable_v<children_type>) {
        std::ranges::swap(payload_, other.payload_);
        std::ranges::swap(children_, other.children_);
    }

    friend void swap(tree& lhs, tree& rhs) noexcept(noexcept(lhs.swap(rhs))) { lhs.swap(rhs); }

    friend bool operator==(tree const&, tree const&) = default;

private:
    template <class SourceChildren>
    void append_copies_of(SourceChildren const& source) {
        if constexpr (requires { children_.reserve(source.size()); }) {
            children_.reserve(source.size());
        }
        for (auto const& entry : source) {
            if constexpr (detail::map_like<children_type>) {
                children_.emplace_back(entry.first, entry.second);
            } else {
                children_.emplace_back(entry);
            }
        }
    }

    BQ_NO_UNIQUE_ADDRESS Payload payload_{};
    children_type children_;
};

namespace pmr {

template <class Payload, template <class> class Children>
inline constexpr bool releasable<bq::tree<Payload, Children>> =
    releasable<Payload> && releasable<typename bq::tree<Payload, Children>::children_type>;

} // namespace pmr

namespace detail {

// ADR 0061: the children check of a Tree inside its own children container is the check being
// computed, so only the Payload is checked.
template <class Payload, template <class> class Children, class Container>
consteval bool releasable_tree_element() {
    using element = tree<Payload, Children>;
    if constexpr (std::is_same_v<typename element::children_type, Container>) {
        return pmr::releasable<Payload>;
    } else {
        return pmr::releasable<element>;
    }
}

template <class Payload, template <class> class Children, class Container>
inline constexpr bool releasable_element<tree<Payload, Children>, Container> =
    releasable_tree_element<Payload, Children, Container>();

} // namespace detail

} // namespace bq

template <class Payload, template <class> class Children, class Alloc>
struct std::uses_allocator<bq::tree<Payload, Children>, Alloc>
    : std::uses_allocator<typename bq::tree<Payload, Children>::children_type, Alloc>::type {};
