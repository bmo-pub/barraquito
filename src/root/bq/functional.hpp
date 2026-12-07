#pragma once

namespace bq {

namespace detail {

struct noop_fn {
    constexpr void operator()(auto&&...) const noexcept {}
};

} // namespace detail

inline constexpr detail::noop_fn noop{};

} // namespace bq
