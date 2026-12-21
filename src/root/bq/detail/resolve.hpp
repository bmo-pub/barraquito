#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/path.hpp>

#include <cstddef>
#include <expected>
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
inline constexpr bool segment_subscripts_in =
    creates_in<Segment, Children> || (resolves_in<Segment, Children> &&
                                      (!creates_on_miss<Segment> || inserts_in<Segment, Children>));

template <class Segment, class Children>
concept subscripts_in = segment_subscripts_in<Segment, Children>;

template <class Segments, class Children>
inline constexpr bool subscripts_all_in = false;

template <class... Segments, class Children>
inline constexpr bool subscripts_all_in<std::tuple<Segments...>, Children> =
    (subscripts_in<std::remove_cvref_t<Segments>, Children> && ...);

template <class P, class Children>
concept creating_path_for =
    path_like<P> &&
    subscripts_all_in<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>,
                      Children>;

template <class P>
concept empty_path =
    path_like<P> &&
    std::tuple_size_v<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>> == 0;

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p) {
    return [&]<std::size_t... Before>(std::index_sequence<Before...>) {
        return (std::size_t{0} + ... + segment_access::length(std::get<Before>(p)));
    }(std::make_index_sequence<Index>{});
}

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p, std::size_t offset) {
    return logical_depth<Index>(p) + segment_access::depth_at(std::get<Index>(p), offset);
}

template <std::size_t Index, class... Segments, class Visit>
constexpr bool for_each_selection(std::tuple<Segments...> const& p, Visit&& visit) {
    return segment_access::for_each_component(std::get<Index>(p), 0, std::forward<Visit>(visit));
}

enum class resolution_mode { read, erase, create };

template <class Tree, class Segment, class Depth>
constexpr Tree* select_or_insert(Tree* current, Segment const& segment, Depth depth) {
    auto& children = current->children();
    using children_type = std::remove_reference_t<decltype(children)>;
    if constexpr (creates_in<Segment, children_type>) {
        if (auto const checked = segment.check_creation(children); !checked) {
            throw resolution_error(depth(), checked.error());
        }
        return &entry_tree<Tree>(segment.insert(children, detached_child(*current)));
    } else {
        auto const selected = segment.select(children);
        if (selected) {
            return &entry_tree<Tree>(*selected);
        }
        if constexpr (inserts_in<Segment, children_type>) {
            if (selected.error() == resolution_errc::missing) {
                return &entry_tree<Tree>(segment.insert(children, detached_child(*current)));
            }
        }
        throw resolution_error(depth(), selected.error());
    }
}

template <resolution_mode Mode, class Tree, class... Segments>
constexpr auto resolve(Tree& root, std::tuple<Segments...> const& p) {
    Tree* current = &root;
    [[maybe_unused]] resolution_failure failure{};
    [[maybe_unused]] bool erased = false;
    bool const reached = [&]<std::size_t... Index>(std::index_sequence<Index...>) {
        [[maybe_unused]] auto resolve_segment = [&]<std::size_t I>() {
            return for_each_selection<I>(
                p, [&](auto const& segment, std::size_t offset, [[maybe_unused]] std::size_t next) {
                    auto const depth = [&] { return logical_depth<I>(p, offset); };
                    if constexpr (Mode == resolution_mode::create) {
                        current = select_or_insert(current, segment, depth);
                        return true;
                    } else {
                        auto& children = current->children();
                        if constexpr (!selects_in<std::remove_cvref_t<decltype(segment)>,
                                                  std::remove_reference_t<decltype(children)>>) {
                            if constexpr (Mode == resolution_mode::read) {
                                failure = {depth(), resolution_errc::creation_not_allowed};
                            }
                            return false;
                        } else {
                            auto const selected = segment.select(children);
                            if (!selected) {
                                if constexpr (Mode == resolution_mode::read) {
                                    failure = {depth(), selected.error()};
                                }
                                return false;
                            }
                            if constexpr (Mode == resolution_mode::erase) {
                                if constexpr (I + 1 == sizeof...(Segments)) {
                                    if (next == no_component) {
                                        children.erase(*selected);
                                        erased = true;
                                        return true;
                                    }
                                }
                            }
                            current = &entry_tree<Tree>(*selected);
                            return true;
                        }
                    }
                });
        };
        return (resolve_segment.template operator()<Index>() && ...);
    }(std::index_sequence_for<Segments...>{});
    if constexpr (Mode == resolution_mode::read) {
        return reached ? std::expected<Tree*, resolution_failure>(current)
                       : std::expected<Tree*, resolution_failure>(std::unexpect, failure);
    } else if constexpr (Mode == resolution_mode::erase) {
        return reached && erased;
    } else {
        return current;
    }
}

} // namespace detail

} // namespace bq
