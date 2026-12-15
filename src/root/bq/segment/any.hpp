#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/ensuring_segment.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq {

template <class Key>
class any_segment : public detail::ensuring_segment<Key> {
public:
    using detail::ensuring_segment<Key>::ensuring_segment;

    template <detail::find_lookup<Key> Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        return detail::find_entry(children, this->key_);
    }
};

template <class Key>
[[nodiscard]] constexpr any_segment<detail::segment_key_t<Key>> any(Key&& key) {
    return any_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
}

} // namespace bq
