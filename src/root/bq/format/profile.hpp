#pragma once

namespace bq::format {

namespace detail {

// Not constructible from {}, so that read(input, {}, allocator) still means read_options.
struct profile_construct {
    explicit profile_construct() = default;
};

} // namespace detail

struct native_t {
    explicit constexpr native_t(detail::profile_construct) noexcept {}
};

struct interop_t {
    explicit constexpr interop_t(detail::profile_construct) noexcept {}
};

inline constexpr native_t native{detail::profile_construct()};
inline constexpr interop_t interop{detail::profile_construct()};

} // namespace bq::format
