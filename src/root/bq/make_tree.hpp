#pragma once

#include <bq/path.hpp>
#include <bq/tree.hpp>

#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail {

template <class Selector>
constexpr decltype(auto) tree_init_selector(Selector&& selector) {
    if constexpr (path_like<std::remove_cvref_t<Selector>>) {
        return std::as_const(selector);
    } else {
        return bq::append(std::forward<Selector>(selector));
    }
}

template <class Tree, class Selector>
concept tree_init_creatable = requires(Tree& tree, Selector&& selector) {
    tree[tree_init_selector(std::forward<Selector>(selector))];
};

template <class Tree, class Selector, class Value>
concept tree_init_writable = requires(Tree& tree, Selector&& selector, Value&& value) {
    tree(tree_init_selector(std::forward<Selector>(selector)), std::forward<Value>(value));
};

template <class>
inline constexpr bool dependent_false = false;

template <class Tree>
class tree_init_operation {
    using apply_function = void (*)(Tree&, tree_init_operation const&);

    class selector_only {
    public:
        template <class Selector>
            requires tree_init_creatable<Tree, Selector>
        selector_only(Selector&& selector) noexcept
            : selector_(std::addressof(selector)), apply_(&create<Selector>) {}

    private:
        friend tree_init_operation;

        void const* selector_;
        apply_function apply_;
    };

public:
    tree_init_operation(selector_only selector) noexcept
        : selector_(selector.selector_), apply_(selector.apply_) {}

    template <class Selector, class Value>
        requires tree_init_writable<Tree, Selector, Value>
    tree_init_operation(Selector&& selector, Value&& value) noexcept
        : selector_(std::addressof(selector)), value_(std::addressof(value)),
          apply_(&write<Selector, Value>) {}

    template <class Selector>
        requires tree_init_creatable<Tree, Selector>
    tree_init_operation(Selector&& selector,
                        std::initializer_list<tree_init_operation> operations) noexcept
        : selector_(std::addressof(selector)), operations_(operations),
          apply_(&create<Selector>) {}

    template <class Selector, class Element>
        requires(!std::same_as<Element, tree_init_operation> &&
                 !tree_init_writable<Tree, Selector, std::initializer_list<Element>>)
    tree_init_operation(Selector&&, std::initializer_list<Element>) {
        static_assert(dependent_false<Element>,
                      "a brace list after a selector is a nested description of {selector, ...} "
                      "operations; spell a value type explicitly, e.g. std::vector<int>{1, 2}");
    }

    void apply(Tree& tree) const { apply_(tree, *this); }

private:
    template <class T>
    static T&& forward_captured(void const* captured) noexcept {
        return std::forward<T>(*static_cast<std::remove_reference_t<T>*>(const_cast<void*>(captured)));
    }

    template <class Selector>
    static void create(Tree& tree, tree_init_operation const& operation) {
        auto& target = tree[tree_init_selector(forward_captured<Selector>(operation.selector_))];
        for (auto const& nested : operation.operations_) {
            nested.apply(target);
        }
    }

    template <class Selector, class Value>
    static void write(Tree& tree, tree_init_operation const& operation) {
        tree(tree_init_selector(forward_captured<Selector>(operation.selector_)),
             forward_captured<Value>(operation.value_));
    }

    void const* selector_;
    void const* value_ = nullptr;
    std::initializer_list<tree_init_operation> operations_{};
    apply_function apply_;
};

template <class Tree>
Tree apply_tree_init(Tree tree, std::initializer_list<tree_init_operation<Tree>> operations) {
    for (auto const& operation : operations) {
        operation.apply(tree);
    }
    return tree;
}

} // namespace detail

template <class Tree>
    requires std::default_initializable<Tree>
[[nodiscard]] Tree make_tree(std::initializer_list<detail::tree_init_operation<Tree>> operations) {
    return detail::apply_tree_init(Tree(), operations);
}

template <class Tree, class Alloc>
    requires std::constructible_from<Tree, Alloc const&>
[[nodiscard]] Tree make_tree(Alloc const& alloc,
                             std::initializer_list<detail::tree_init_operation<Tree>> operations) {
    return detail::apply_tree_init(Tree(alloc), operations);
}

} // namespace bq
