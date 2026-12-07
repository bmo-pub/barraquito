#pragma once

#include <bq/tree.hpp>

#include <concepts>
#include <cstddef>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail::views {

template <class Element>
concept tree_element = requires { typename tree_base_t<Element>; };

template <class Range>
concept tree_range =
    std::ranges::viewable_range<Range> && tree_element<std::ranges::range_reference_t<Range>>;

template <class Element>
concept entry_element =
    requires(Element&& e) { requires tree_element<decltype((std::forward<Element>(e).second))>; };

template <class Range>
concept range_of_trees_or_entries =
    std::ranges::range<Range> && (tree_element<std::ranges::range_reference_t<Range>> ||
                                  entry_element<std::ranges::range_reference_t<Range>>);

template <class Adaptor>
concept adaptor_closure =
    !std::ranges::range<Adaptor> && requires(Adaptor const& adaptor) { adaptor | std::views::all; };

// A range is a policy only as a fallback that converts to `T`: any other range, and any range
// adaptor closure, is an operand of the adaptor, not its policy.
template <class Policy, class T>
concept policy_for = std::same_as<Policy, std::nullopt_t> || std::same_as<Policy, std::nullptr_t> ||
                     (!range_of_trees_or_entries<Policy> && !adaptor_closure<Policy> &&
                      (!std::ranges::range<Policy> || std::convertible_to<Policy const&, T>));

struct no_policy {};

template <class T, class Policy>
struct decode_element {
    [[no_unique_address]] Policy policy;

    template <tree_element Tree>
        requires std::same_as<Policy, no_policy> &&
                 requires(Tree&& tree) { std::forward<Tree>(tree).template as<T>(); }
    constexpr decltype(auto) operator()(Tree&& tree) const {
        return std::forward<Tree>(tree).template as<T>();
    }

    template <tree_element Tree>
        requires(!std::same_as<Policy, no_policy>) && requires(Tree&& tree, Policy const& policy) {
            std::forward<Tree>(tree).template as<T>(policy);
        }
    constexpr decltype(auto) operator()(Tree&& tree) const {
        return std::forward<Tree>(tree).template as<T>(policy);
    }
};

template <class T, class Policy>
struct as_closure : std::ranges::range_adaptor_closure<as_closure<T, Policy>> {
    [[no_unique_address]] Policy policy;

    template <tree_range Range>
        requires std::regular_invocable<decode_element<T, Policy> const&,
                                        std::ranges::range_reference_t<Range>>
    constexpr auto operator()(Range&& range) const {
        return std::views::transform(std::forward<Range>(range), decode_element<T, Policy>{policy});
    }
};

template <class T>
struct as_fn : std::ranges::range_adaptor_closure<as_fn<T>> {
    template <tree_range Range>
        requires std::invocable<as_closure<T, no_policy> const&, Range>
    constexpr auto operator()(Range&& range) const {
        return as_closure<T, no_policy>{}(std::forward<Range>(range));
    }

    template <class Policy>
        requires policy_for<std::decay_t<Policy>, T> &&
                 std::constructible_from<std::decay_t<Policy>, Policy>
    constexpr auto operator()(Policy&& policy) const {
        return as_closure<T, std::decay_t<Policy>>{{}, std::forward<Policy>(policy)};
    }
};

} // namespace detail::views

namespace views {

template <class T>
inline constexpr detail::views::as_fn<T> as{};

} // namespace views

} // namespace bq
