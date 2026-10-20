#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>
#include <bq/resolution_error.hpp>

#include <cstddef>
#include <expected>
#include <iterator>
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

    template <std::ranges::random_access_range Children>
        requires detail::contiguous_equal_range<Children, Key> ||
                 (detail::equal_range_lookup<Children, Key> && detail::key_eq_lookup<Children, Key>)
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        if constexpr (detail::contiguous_equal_range<Children, Key>) {
            return detail::matching_entries(children, key_).and_then([this](auto matches) {
                auto [first, last] = matches;
                return detail::nth_position(first, last - first, index_);
            });
        } else {
            return scan_for_match(children);
        }
    }

private:
    template <class Children>
    constexpr auto scan_for_match(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        if (index_ == 0 || index_ == -1) {
            return first_or_last_match(children);
        }
        auto const& key = detail::lookup_key_in<Children>(key_);
        auto const matches = [&, equal = children.key_eq()](auto const& entry) {
            return static_cast<bool>(equal(entry.first, key));
        };
        if (index_ > 0) {
            return nth_match(std::ranges::begin(children), std::ranges::end(children), index_,
                             matches);
        }
        auto const found = nth_match(std::make_reverse_iterator(std::ranges::end(children)),
                                     std::make_reverse_iterator(std::ranges::begin(children)),
                                     -(index_ + 1), matches);
        return found.transform([](auto reversed) { return std::prev(reversed.base()); });
    }

    template <class Children>
    constexpr auto first_or_last_match(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
        using iterator = std::ranges::iterator_t<Children>;
        return detail::matching_entries(children, key_).transform([this](auto matches) {
            auto [first, last] = matches;
            iterator best(first);
            while (++first != last) {
                iterator const candidate(first);
                if (index_ == 0 ? candidate < best : best < candidate) {
                    best = candidate;
                }
            }
            return best;
        });
    }

    template <class Iterator, class Matches>
    static constexpr std::expected<Iterator, resolution_errc>
    nth_match(Iterator first, Iterator last, std::ptrdiff_t match_index, Matches const& matches) {
        std::ptrdiff_t seen = 0;
        for (; first != last; ++first) {
            if (matches(*first) && seen++ == match_index) {
                return first;
            }
        }
        return std::unexpected(seen == 0 ? resolution_errc::missing : resolution_errc::out_of_range);
    }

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
