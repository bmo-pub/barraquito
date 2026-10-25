#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/path.hpp>
#include <bq/resolution_error.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

namespace detail {

template <class Segment, class Children>
concept resolves_in = segment_access::resolves_in<Segment, Children>;

template <class Segments, class Children>
inline constexpr bool selects_all_in = false;

template <class... Segments, class Children>
inline constexpr bool selects_all_in<std::tuple<Segments...>, Children> =
    (resolves_in<std::remove_cvref_t<Segments>, Children> && ...);

template <class P, class Children>
concept path_for =
    path_like<P> &&
    selects_all_in<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>, Children>;

template <class Segment, class Children>
concept creates_in =
    requires(Segment const& segment, Children& children) { segment.check_creation(children); };

template <class Segment, class Children>
concept inserts_in = requires(Segment const& segment, Children& children,
                              typename child_tree<Children>::type&& tree) {
    segment.insert(children, std::move(tree));
};

template <class Segment, class Children>
concept subscripts_in =
    creates_in<Segment, Children> ||
    (resolves_in<Segment, Children> && (!creates_on_miss<Segment> || inserts_in<Segment, Children>));

template <class Segments, class Children>
inline constexpr bool subscripts_all_in = false;

template <class... Segments, class Children>
inline constexpr bool subscripts_all_in<std::tuple<Segments...>, Children> =
    (subscripts_in<std::remove_cvref_t<Segments>, Children> && ...);

template <class P, class Children>
concept creating_path_for =
    path_like<P> &&
    subscripts_all_in<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>, Children>;

template <class P>
concept empty_path =
    path_like<P> &&
    std::tuple_size_v<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>> == 0;

template <class Segment>
constexpr std::size_t logical_length(Segment const& s) {
    return segment_access::depth_at(s, no_component) + 1;
}

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p) {
    return [&]<std::size_t... Before>(std::index_sequence<Before...>) {
        return (std::size_t{0} + ... + logical_length(std::get<Before>(p)));
    }(std::make_index_sequence<Index>{});
}

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p, std::size_t offset) {
    return logical_depth<Index>(p) + segment_access::depth_at(std::get<Index>(p), offset);
}

template <std::size_t Index, class... Segments, class Visit>
constexpr bool for_each_selection(std::tuple<Segments...> const& p, std::size_t offset,
                                  Visit&& visit) {
    return segment_access::for_each_component(std::get<Index>(p), offset,
                                               std::forward<Visit>(visit));
}

template <std::size_t Count, class Tree, class... Segments>
constexpr std::expected<Tree*, resolution_failure> resolve_prefix(Tree& root,
                                                            std::tuple<Segments...> const& p) {
    Tree* current = &root;
    resolution_failure failure{};
    bool const found = [&]<std::size_t... Index>(std::index_sequence<Index...>) {
        [[maybe_unused]] auto resolve_segment = [&]<std::size_t I>() {
            return for_each_selection<I>(
                p, 0, [&](auto const& segment, std::size_t offset, std::size_t) {
                    auto const selected = segment.select(current->children());
                    if (!selected) {
                        failure = {logical_depth<I>(p, offset), selected.error()};
                        return false;
                    }
                    current = &entry_tree<Tree>(*selected);
                    return true;
                });
        };
        return (resolve_segment.template operator()<Index>() && ...);
    }(std::make_index_sequence<Count>{});
    if (!found) {
        return std::unexpected(failure);
    }
    return current;
}

template <class Tree, class... Segments>
constexpr std::expected<Tree*, resolution_failure> resolve(Tree& root,
                                                     std::tuple<Segments...> const& p) {
    return resolve_prefix<sizeof...(Segments)>(root, p);
}

template <class Tree, class... Segments>
constexpr bool erase(Tree& root, std::tuple<Segments...> const& p) {
    constexpr auto last = sizeof...(Segments) - 1;
    auto const parent = resolve_prefix<last>(root, p);
    if (!parent) {
        return false;
    }
    Tree* current = *parent;
    return for_each_selection<last>(
        p, 0, [&](auto const& segment, std::size_t, std::size_t next) {
            auto& children = current->children();
            auto const selected = segment.select(children);
            if (!selected) {
                return false;
            }
            if (next == no_component) {
                children.erase(*selected);
            } else {
                current = &entry_tree<Tree>(*selected);
            }
            return true;
        });
}

template <class Segment, class Children, class Depth>
constexpr auto select_existing_or_new(Segment const& segment, Children& children, Depth depth)
    -> std::optional<std::ranges::iterator_t<Children>> {
    if constexpr (creates_in<Segment, Children>) {
        if (auto const checked = segment.check_creation(children); !checked) {
            throw resolution_error(depth(), checked.error());
        }
        return std::nullopt;
    } else {
        auto const selected = segment.select(children);
        if (selected) {
            return *selected;
        }
        if (selected.error() == resolution_errc::missing && inserts_in<Segment, Children>) {
            return std::nullopt;
        }
        throw resolution_error(depth(), selected.error());
    }
}

template <std::size_t Index, class Tree, class... Segments>
constexpr void build_chain(Tree& current, std::tuple<Segments...> const& p,
                           std::size_t offset = 0) {
    if constexpr (Index < sizeof...(Segments)) {
        Tree* tip = &current;
        bool const built = for_each_selection<Index>(
            p, offset, [&](auto const& segment, std::size_t component, std::size_t) {
                auto& children = tip->children();
                select_existing_or_new(segment, children,
                                       [&] { return logical_depth<Index>(p, component); });
                if constexpr (inserts_in<std::remove_cvref_t<decltype(segment)>,
                                         std::remove_reference_t<decltype(children)>>) {
                    tip = &entry_tree<Tree>(segment.insert(children, detached_child(*tip)));
                    return true;
                } else {
                    return false;
                }
            });
        if (built) {
            build_chain<Index + 1>(*tip, p);
        }
    }
}

template <class Tree>
constexpr Tree* chain_end(Tree* tree) {
    while (!std::ranges::empty(tree->children())) {
        tree = &entry_tree<Tree>(std::ranges::begin(tree->children()));
    }
    return tree;
}

template <std::size_t Index = 0, class Tree, class... Segments>
constexpr Tree* resolve_or_create(Tree& current, std::tuple<Segments...> const& p) {
    if constexpr (Index == sizeof...(Segments)) {
        return &current;
    } else {
        Tree* tip = &current;
        Tree* created = nullptr;
        for_each_selection<Index>(
            p, 0, [&](auto const& segment, std::size_t component, std::size_t next) {
                auto& children = tip->children();
                auto const located = select_existing_or_new(
                    segment, children, [&] { return logical_depth<Index>(p, component); });
                if constexpr (inserts_in<std::remove_cvref_t<decltype(segment)>,
                                         std::remove_reference_t<decltype(children)>>) {
                    if (!located) {
                        auto chain = detached_child(*tip);
                        if (next == no_component) {
                            build_chain<Index + 1>(chain, p);
                        } else {
                            build_chain<Index>(chain, p, next);
                        }
                        // Children may relocate elements on move, so pointers into the chain
                        // are stale; a new chain has one Entry per level.
                        created = chain_end(
                            &entry_tree<Tree>(segment.insert(children, std::move(chain))));
                        return false;
                    }
                }
                tip = &entry_tree<Tree>(*located);
                return true;
            });
        if (created) {
            return created;
        }
        return resolve_or_create<Index + 1>(*tip, p);
    }
}

} // namespace detail

} // namespace bq
