#pragma once

#include <bq/detail/segment_base.hpp>
#include <bq/segment/any.hpp>
#include <bq/segment/create.hpp>
#include <bq/segment/locator.hpp>
#include <bq/segment/nth.hpp>
#include <bq/segment/single.hpp>

#include <concepts>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

template <class... Segments>
    requires(sizeof...(Segments) > 0)
class path {
public:
    template <class... Args>
        requires(sizeof...(Args) == sizeof...(Segments) &&
                 (std::constructible_from<Segments, Args> && ...))
    constexpr explicit path(Args&&... segments) : segments_(std::forward<Args>(segments)...) {}

    [[nodiscard]] constexpr std::tuple<Segments...> const& segments() const& noexcept {
        return segments_;
    }

    [[nodiscard]] constexpr std::tuple<Segments...>&& segments() && noexcept {
        return std::move(segments_);
    }

private:
    std::tuple<Segments...> segments_;
};

template <class... Segments>
path(Segments...) -> path<Segments...>;

namespace detail {

template <class T>
inline constexpr bool is_path = false;

template <class... Segments>
inline constexpr bool is_path<path<Segments...>> = true;

template <class T>
concept path_like = segment<T> || is_path<T>;

template <class P>
constexpr auto const& segments_of(P const& p) noexcept {
    return p.segments();
}

template <segment S>
constexpr std::tuple<S const&> segments_of(S const& s) noexcept {
    return std::tie(s);
}

template <class P>
constexpr auto forward_segments(P&& p) noexcept {
    if constexpr (segment<std::remove_cvref_t<P>>) {
        return std::forward_as_tuple(std::forward<P>(p));
    } else {
        return std::apply(
            [](auto&&... segments) {
                return std::forward_as_tuple(std::forward<decltype(segments)>(segments)...);
            },
            std::forward<P>(p).segments());
    }
}

template <class... Segments>
constexpr auto make_path(std::tuple<Segments...>&& segments) {
    return std::apply(
        [](auto&&... segments) {
            return path<std::remove_cvref_t<decltype(segments)>...>(
                std::forward<decltype(segments)>(segments)...);
        },
        std::move(segments));
}

} // namespace detail

template <class Lhs, class Rhs>
    requires detail::path_like<std::remove_cvref_t<Lhs>> &&
             detail::path_like<std::remove_cvref_t<Rhs>>
[[nodiscard]] constexpr auto operator/(Lhs&& lhs, Rhs&& rhs) {
    return detail::make_path(std::tuple_cat(detail::forward_segments(std::forward<Lhs>(lhs)),
                                            detail::forward_segments(std::forward<Rhs>(rhs))));
}

} // namespace bq
