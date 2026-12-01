#pragma once

#include <concepts>
#include <string_view>
#include <type_traits>

namespace bq::format {

namespace detail {

// Not constructible from {}, so that read(input, {}, allocator) still means read_options.
struct profile_construct {
    explicit profile_construct() = default;
};

} // namespace detail

namespace profile {

struct native_t {
    static constexpr std::string_view name = "native";

    explicit constexpr native_t(detail::profile_construct) noexcept {}
};

struct interop_t {
    static constexpr std::string_view name = "interop";

    explicit constexpr interop_t(detail::profile_construct) noexcept {}
};

inline constexpr native_t native{detail::profile_construct()};
inline constexpr interop_t interop{detail::profile_construct()};

} // namespace profile

namespace detail {

template <class Profile, class Native, class Interop>
using by_profile = std::conditional_t<std::same_as<Profile, profile::native_t>, Native, Interop>;

} // namespace detail

} // namespace bq::format

namespace bq {
namespace profile = bq::format::profile;
} // namespace bq
