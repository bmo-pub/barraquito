#pragma once

#include <bq/detail/children.hpp>
#include <bq/detail/segment_base.hpp>

#include <utility>

namespace bq {

namespace detail {

template <class Key>
class appending_key_segment : public segment_base {
public:
    static constexpr bool creates_on_miss = true;

    constexpr explicit appending_key_segment(Key key) : key_(std::move(key)) {}

    template <insertable<Key, children_end::back> Children, class Tree>
    constexpr auto insert(Children& children, Tree&& tree) const {
        return insert_entry<children_end::back>(children, key_, std::forward<Tree>(tree));
    }

protected:
    Key key_;
};

} // namespace detail

} // namespace bq
