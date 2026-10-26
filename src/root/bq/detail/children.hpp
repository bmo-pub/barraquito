#pragma once

#include <bq/detail/segment_key.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

enum class resolution_errc { missing, ambiguous, out_of_range, exists };

namespace detail {

struct resolution_failure {
    std::size_t depth;
    resolution_errc reason;
};

} // namespace detail

class resolution_error : public std::out_of_range {
public:
    resolution_error(std::size_t depth, resolution_errc reason)
        : resolution_error(detail::resolution_failure{depth, reason}) {}

    explicit resolution_error(detail::resolution_failure failure)
        : std::out_of_range(message(failure)), failure_(failure) {}

    [[nodiscard]] std::size_t depth() const noexcept { return failure_.depth; }

    [[nodiscard]] resolution_errc reason() const noexcept { return failure_.reason; }

private:
    static std::string message(detail::resolution_failure failure) {
        constexpr char const* names[] = {"missing", "ambiguous", "out_of_range", "exists"};
        return std::string("bq::resolution_error: ") + names[static_cast<int>(failure.reason)] +
               " at depth " + std::to_string(failure.depth);
    }

    detail::resolution_failure failure_;
};

namespace detail {

template <class Children>
concept map_like = requires {
    typename Children::key_type;
    typename Children::mapped_type;
};

template <class Key>
constexpr auto const& lookup_key(Key const& key) noexcept {
    return static_cast<std::unwrap_reference_t<Key> const&>(key);
}

template <class Children>
concept heterogeneous_lookup =
    requires { typename Children::key_compare::is_transparent; } ||
    requires {
        typename Children::hasher::is_transparent;
        typename Children::key_equal::is_transparent;
    };

template <class Children, class Key>
concept converts_text_for_lookup =
    is_text_key<std::unwrap_reference_t<Key>> && map_like<Children> &&
    !heterogeneous_lookup<Children> &&
    !std::same_as<typename Children::key_type, std::unwrap_reference_t<Key>> &&
    std::constructible_from<typename Children::key_type, std::unwrap_reference_t<Key> const&>;

template <class Children, class Key>
constexpr decltype(auto) lookup_key_in(Key const& key) {
    if constexpr (converts_text_for_lookup<Children, Key>) {
        return typename Children::key_type(lookup_key(key));
    } else {
        return lookup_key(key);
    }
}

template <class Children, class Key>
concept equal_range_lookup = requires(Children& children, Key const& key) {
    requires std::constructible_from<
        std::ranges::iterator_t<Children>,
        std::tuple_element_t<0, decltype(children.equal_range(lookup_key_in<Children>(key)))>>;
};

template <class Children, class Key>
concept contiguous_equal_range =
    equal_range_lookup<Children, Key> && requires(Children& children, Key const& key) {
        requires std::same_as<
            std::ranges::iterator_t<Children>,
            std::tuple_element_t<0, decltype(children.equal_range(lookup_key_in<Children>(key)))>>;
    };

template <class Children, class Key>
concept key_eq_lookup = requires(Children& children, Key const& key) {
    {
        children.key_eq()(std::ranges::begin(children)->first, lookup_key_in<Children>(key))
    } -> std::convertible_to<bool>;
};

template <class Children, class Key>
concept nth_lookup = requires(Children& children, Key const& key, std::ptrdiff_t index) {
    {
        children.find_nth(lookup_key_in<Children>(key), index)
    } -> std::same_as<std::ranges::iterator_t<Children>>;
    { children.contains(lookup_key_in<Children>(key)) } -> std::convertible_to<bool>;
};

enum class children_end { front, back };

template <class Children, class Key>
concept nth_key_lookup = std::ranges::random_access_range<Children> &&
                         (nth_lookup<Children, Key> || contiguous_equal_range<Children, Key> ||
                          (equal_range_lookup<Children, Key> && key_eq_lookup<Children, Key>));

template <class Children, class Key>
concept find_lookup =
    requires(Children& children, Key const& key) { children.find(lookup_key_in<Children>(key)); };

template <class Iterator>
constexpr auto nth_position(Iterator first, std::ptrdiff_t size, std::ptrdiff_t index)
    -> std::expected<Iterator, resolution_errc> {
    if (index < -size || index >= size) {
        return std::unexpected(resolution_errc::out_of_range);
    }
    return first + (index < 0 ? index + size : index);
}

template <class Children, class Key>
constexpr auto matching_entries(Children& children, Key const& key)
    -> std::expected<decltype(children.equal_range(lookup_key_in<Children>(key))), resolution_errc> {
    auto const matches = children.equal_range(lookup_key_in<Children>(key));
    auto const& [first, last] = matches;
    if (first == last) {
        return std::unexpected(resolution_errc::missing);
    }
    return matches;
}

template <class Children, class Key>
    requires find_lookup<Children, Key>
constexpr auto find_entry(Children& children, Key const& key)
    -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
    auto const found = children.find(lookup_key_in<Children>(key));
    if (found == std::ranges::end(children)) {
        return std::unexpected(resolution_errc::missing);
    }
    return found;
}

template <class Children, class Lookup>
constexpr auto first_or_last_match(Children& children, Lookup const& lookup, children_end end)
    -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
    using iterator = std::ranges::iterator_t<Children>;
    auto [match, last] = children.equal_range(lookup);
    if (match == last) {
        return std::unexpected(resolution_errc::missing);
    }
    iterator best(match);
    while (++match != last) {
        iterator const candidate(match);
        if (end == children_end::front ? candidate < best : best < candidate) {
            best = candidate;
        }
    }
    return best;
}

template <class Iterator, class Matches>
constexpr auto nth_match(Iterator first, Iterator last, std::ptrdiff_t match_index,
                         Matches const& matches) -> std::expected<Iterator, resolution_errc> {
    std::ptrdiff_t seen = 0;
    for (; first != last; ++first) {
        if (matches(*first) && seen++ == match_index) {
            return first;
        }
    }
    return std::unexpected(seen == 0 ? resolution_errc::missing : resolution_errc::out_of_range);
}

template <class Children, class Lookup>
constexpr auto scanned_match(Children& children, Lookup const& lookup, std::ptrdiff_t index)
    -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
    auto const matches = [&, equal = children.key_eq()](auto const& entry) {
        return static_cast<bool>(equal(entry.first, lookup));
    };
    if (index >= 0) {
        return nth_match(std::ranges::begin(children), std::ranges::end(children), index, matches);
    }
    return nth_match(std::make_reverse_iterator(std::ranges::end(children)),
                     std::make_reverse_iterator(std::ranges::begin(children)), -(index + 1),
                     matches)
        .transform([](auto reversed) { return std::prev(reversed.base()); });
}

template <class Children, class Key>
    requires nth_key_lookup<Children, Key>
constexpr auto nth_entry(Children& children, Key const& key, std::ptrdiff_t index)
    -> std::expected<std::ranges::iterator_t<Children>, resolution_errc> {
    auto const& lookup = lookup_key_in<Children>(key);
    if constexpr (nth_lookup<Children, Key>) {
        auto const found = children.find_nth(lookup, index);
        if (found == std::ranges::end(children)) {
            return std::unexpected(children.contains(lookup) ? resolution_errc::out_of_range
                                                             : resolution_errc::missing);
        }
        return found;
    } else if constexpr (contiguous_equal_range<Children, Key>) {
        auto const [first, last] = children.equal_range(lookup);
        if (first == last) {
            return std::unexpected(resolution_errc::missing);
        }
        return nth_position(first, last - first, index);
    } else {
        if (index == 0 || index == -1) {
            return first_or_last_match(children, lookup,
                                       index == 0 ? children_end::front : children_end::back);
        }
        return scanned_match(children, lookup, index);
    }
}

template <class Children>
concept sequence_ordered =
    (map_like<Children> &&
     requires(Children& children, typename Children::key_type&& key,
              typename Children::mapped_type&& tree) {
         children.emplace_back(std::move(key), std::move(tree));
     }) ||
    (!map_like<Children> &&
     requires(Children& children, std::ranges::range_value_t<Children>&& tree) {
         children.emplace_back(std::move(tree));
     });

template <class Children>
concept hinted_order =
    map_like<Children> && requires(Children& children, typename Children::key_type&& key,
                                   typename Children::mapped_type&& tree) {
        children.emplace_hint(children.end(), std::move(key), std::move(tree));
    };

template <class Children>
concept unique_keys =
    map_like<Children> &&
    (requires(Children& children, typename Children::value_type&& entry) {
        {
            children.insert(std::move(entry))
        } -> std::same_as<std::pair<std::ranges::iterator_t<Children>, bool>>;
    } || requires(Children& children, typename Children::key_type&& key,
                  typename Children::mapped_type&& tree) {
        {
            children.emplace_back(std::move(key), std::move(tree))
        } -> std::same_as<std::pair<std::ranges::iterator_t<Children>, bool>>;
    });

struct no_key {};

template <class Children, class Key>
concept entry_key_for =
    map_like<Children> &&
    (std::same_as<Key, no_key> || std::constructible_from<typename Children::key_type, Key const&>);

template <class Children, class Key, children_end End>
concept insertable_entry_key =
    (End == children_end::back && !std::same_as<Key, no_key> && hinted_order<Children> &&
     entry_key_for<Children, Key>) ||
    (sequence_ordered<Children> &&
     (map_like<Children> ? entry_key_for<Children, Key> : std::same_as<Key, no_key>));

template <class Children, class Key, children_end End>
concept insertable = insertable_entry_key<Children, std::unwrap_reference_t<Key>, End>;

template <class Children, class Key>
constexpr decltype(auto) entry_key(Key const& key) {
    if constexpr (std::same_as<Key, no_key>) {
        return typename Children::key_type{};
    } else {
        return key;
    }
}

template <class Children, class Key>
constexpr bool contains_entry_key(Children& children, Key const& key) {
    return children.find(lookup_key_in<Children>(entry_key<Children>(lookup_key(key)))) !=
           std::ranges::end(children);
}

template <children_end End, class Children, class Key, class Tree>
constexpr std::ranges::iterator_t<Children> insert_entry(Children& children, Key const& key,
                                                         Tree&& tree) {
    auto const position =
        End == children_end::back ? std::ranges::end(children) : std::ranges::begin(children);
    if constexpr (!map_like<Children>) {
        return children.emplace(position, std::forward<Tree>(tree));
    } else if constexpr (sequence_ordered<Children>) {
        auto inserted = children.emplace(position, entry_key<Children>(lookup_key(key)),
                                         std::forward<Tree>(tree));
        if constexpr (requires { inserted.second; }) {
            return inserted.first;
        } else {
            return inserted;
        }
    } else {
        return children.emplace_hint(position, entry_key<Children>(lookup_key(key)),
                                     std::forward<Tree>(tree));
    }
}

template <class Children>
struct child_tree {
    using type = std::ranges::range_value_t<Children>;
};

template <map_like Children>
struct child_tree<Children> {
    using type = Children::mapped_type;
};

template <class Tree, class Iterator>
constexpr Tree& entry_tree(Iterator it) noexcept {
    if constexpr (requires { (*it).second; }) {
        return (*it).second;
    } else {
        return *it;
    }
}

template <class Tree>
constexpr Tree detached_child(Tree& parent) {
    if constexpr (requires { Tree(parent.get_allocator()); }) {
        return Tree(parent.get_allocator());
    } else {
        return Tree();
    }
}

} // namespace detail

} // namespace bq
