#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/config.hpp>
#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>

#include <concepts>
#include <expected>
#include <utility>

namespace bq {

namespace detail {

template <class Key, children_end End>
class creating_segment : public segment_base {
public:
    constexpr creating_segment()
        requires std::same_as<Key, no_key>
    = default;

    constexpr explicit creating_segment(Key key) : key_(std::move(key)) {}

    template <insertable<Key, End> Children>
    constexpr std::expected<void, resolution_errc> check_creation(Children& children) const {
        if constexpr (unique_keys<Children>) {
            if (contains_entry_key(children, key_)) {
                return std::unexpected(resolution_errc::exists);
            }
        }
        return {};
    }

    template <insertable<Key, End> Children, class Tree>
    constexpr auto insert(Children& children, Tree&& tree) const {
        return insert_entry<End>(children, key_, std::forward<Tree>(tree));
    }

private:
    BQ_NO_UNIQUE_ADDRESS Key key_{};
};

template <class Segment>
inline constexpr bool is_creating_segment = false;

template <class Key, children_end End>
inline constexpr bool is_creating_segment<creating_segment<Key, End>> = true;

} // namespace detail

template <class Key = detail::no_key>
using append_segment = detail::creating_segment<Key, detail::children_end::back>;

template <class Key = detail::no_key>
using prepend_segment = detail::creating_segment<Key, detail::children_end::front>;

[[nodiscard]] constexpr append_segment<> append() noexcept {
    return {};
}

template <class Key>
[[nodiscard]] constexpr append_segment<detail::segment_key_t<Key>> append(Key&& key) {
    return append_segment<detail::segment_key_t<Key>>(
        detail::make_segment_key(std::forward<Key>(key)));
}

[[nodiscard]] constexpr prepend_segment<> prepend() noexcept {
    return {};
}

template <class Key>
[[nodiscard]] constexpr prepend_segment<detail::segment_key_t<Key>> prepend(Key&& key) {
    return prepend_segment<detail::segment_key_t<Key>>(
        detail::make_segment_key(std::forward<Key>(key)));
}

} // namespace bq
