#pragma once

#include <bq/detail/appending_key_segment.hpp>
#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>
#include <bq/resolution_error.hpp>

#include <expected>
#include <ranges>
#include <utility>

namespace bq {

template <class Key>
class any_segment : public detail::appending_key_segment<Key> {
public:
    using detail::appending_key_segment<Key>::appending_key_segment;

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
