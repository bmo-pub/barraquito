#pragma once

#include <bq/detail/appending_key_segment.hpp>
#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>

#include <expected>
#include <iterator>
#include <ranges>
#include <utility>

namespace bq {

template <class Key>
class single_segment : public detail::appending_key_segment<Key> {
public:
    using detail::appending_key_segment<Key>::appending_key_segment;

    template <detail::equal_range_lookup<Key> Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        auto [first, last] = children.equal_range(detail::lookup_key_in<Children>(this->key_));
        if (first == last) {
            return std::unexpected(resolution_errc::missing);
        }
        if (std::next(first) != last) {
            return std::unexpected(resolution_errc::ambiguous);
        }
        return std::ranges::iterator_t<Children>(first);
    }
};

template <class Key>
[[nodiscard]] constexpr single_segment<detail::segment_key_t<Key>> single(Key&& key) {
    return single_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
}

} // namespace bq
