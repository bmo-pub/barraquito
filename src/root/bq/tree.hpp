#pragma once

#include <bq/detail/config.hpp>
#include <bq/path.hpp>

#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace bq {

namespace detail {

template <class P, class Tree>
concept path_for_tree =
    path_for<P, std::remove_reference_t<decltype(std::declval<Tree&>().children())>>;

} // namespace detail

template <class Payload, template <class> class Children = std::vector>
    requires std::is_object_v<Payload>
class tree {
public:
    using payload_type = Payload;
    using children_type = Children<tree>;

    tree() = default;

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

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] auto&& resolve(this Self&& self, Path const& p) {
        auto const found = detail::resolve(self, detail::as_path(p));
        if (!found) {
            throw path_error(found.error());
        }
        return std::forward_like<Self>(**found);
    }

    template <class Self, detail::path_for_tree<Self> Path>
    [[nodiscard]] std::remove_reference_t<Self>*
    resolve(this Self&& self, Path const& p,
            std::type_identity_t<std::remove_reference_t<Self>>* fallback) {
        return detail::resolve(self, detail::as_path(p)).value_or(fallback);
    }

    template <class Self, detail::path_for_tree<Self> Path>
        requires(!std::is_lvalue_reference_v<Self>)
    std::remove_reference_t<Self>*
    resolve(this Self&&, Path const&,
            std::type_identity_t<std::remove_reference_t<Self>>*) = delete;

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
    BQ_NO_UNIQUE_ADDRESS Payload payload_{};
    children_type children_;
};

} // namespace bq

template <class Payload, template <class> class Children, class Alloc>
struct std::uses_allocator<bq::tree<Payload, Children>, Alloc>
    : std::uses_allocator<typename bq::tree<Payload, Children>::children_type, Alloc>::type {};
