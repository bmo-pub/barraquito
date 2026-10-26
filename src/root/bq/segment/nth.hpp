#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>
#include <bq/resolution_error.hpp>

#include <cstddef>
#include <expected>
#include <ranges>
#include <utility>

namespace bq {

class nth_segment : public detail::segment_base {
public:
    constexpr explicit nth_segment(std::ptrdiff_t index) noexcept : index_(index) {}

    template <std::ranges::random_access_range Children>
        requires std::ranges::sized_range<Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        return detail::nth_position(std::ranges::begin(children), std::ranges::ssize(children),
                                    index_);
    }

private:
    std::ptrdiff_t index_;
};

[[nodiscard]] constexpr nth_segment nth(std::ptrdiff_t index) noexcept {
    return nth_segment(index);
}

template <class Key>
class nth_key_segment : public detail::segment_base {
public:
    constexpr nth_key_segment(Key key, std::ptrdiff_t index)
        : key_(std::move(key)), index_(index) {}

    template <detail::nth_key_lookup<Key> Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        return detail::nth_entry(children, key_, index_);
    }

private:
    Key key_;
    std::ptrdiff_t index_;
};

template <class Key>
[[nodiscard]] constexpr nth_key_segment<detail::segment_key_t<Key>> nth(Key&& key,
                                                                      std::ptrdiff_t index) {
    return nth_key_segment<detail::segment_key_t<Key>>(
        detail::make_segment_key(std::forward<Key>(key)), index);
}

} // namespace bq
