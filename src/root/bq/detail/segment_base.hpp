#pragma once

#include <concepts>
#include <cstddef>
#include <utility>

namespace bq {

namespace detail {

inline constexpr std::size_t no_component = static_cast<std::size_t>(-1);

template <class Segment, class Children>
concept selects_in =
    requires(Segment const& segment, Children& children) { segment.select(children); };

class segment_base {
    friend struct segment_access;

    template <class Self, class Children>
    static constexpr bool resolves_in = selects_in<Self, Children>;

    template <class Self, class Visit>
    constexpr bool for_each_component(this Self const& self, std::size_t, Visit&& visit) {
        return std::forward<Visit>(visit)(self, 0, no_component);
    }

    static constexpr std::size_t depth_at(std::size_t) noexcept { return 0; }

    static constexpr std::size_t length() noexcept { return 1; }
};

template <class T>
concept segment = std::derived_from<T, segment_base>;

template <class T>
inline constexpr bool creates_on_miss = requires { requires T::creates_on_miss; };

struct segment_access {
    template <class Segment, class Children>
    static constexpr bool resolves_in = Segment::template resolves_in<Segment, Children>;

    template <class Segment, class Visit>
    static constexpr bool for_each_component(Segment const& segment, std::size_t offset,
                                             Visit&& visit) {
        return segment.for_each_component(offset, std::forward<Visit>(visit));
    }

    template <class Segment>
    static constexpr std::size_t depth_at(Segment const& segment, std::size_t offset) {
        return segment.depth_at(offset);
    }

    template <class Segment>
    static constexpr std::size_t length(Segment const& segment) {
        return segment.length();
    }
};

} // namespace detail

} // namespace bq
