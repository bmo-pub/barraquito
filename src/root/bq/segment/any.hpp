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

    template <class Children>
        requires requires(Children& children, Key const& key) {
            children.find(detail::lookup_key_in<Children>(key));
        }
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        auto const found = children.find(detail::lookup_key_in<Children>(this->key_));
        if (found == std::ranges::end(children)) {
            return std::unexpected(resolution_errc::missing);
        }
        return found;
    }
};

template <class Key>
[[nodiscard]] constexpr any_segment<detail::segment_key_t<Key>> any(Key&& key) {
    return any_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
}

} // namespace bq
