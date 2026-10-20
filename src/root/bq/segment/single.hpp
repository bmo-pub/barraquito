#pragma once

#include <bq/detail/appending_key_segment.hpp>
#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>
#include <bq/resolution_error.hpp>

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
        using iterator = std::ranges::iterator_t<Children>;
        return detail::matching_entries(children, this->key_)
            .and_then([](auto matches) -> std::expected<iterator, resolution_errc> {
                auto [first, last] = matches;
                if (std::next(first) != last) {
                    return std::unexpected(resolution_errc::ambiguous);
                }
                return iterator(first);
            });
    }
};

template <class Key>
[[nodiscard]] constexpr single_segment<detail::segment_key_t<Key>> single(Key&& key) {
    return single_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
}

} // namespace bq
