#pragma once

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

enum class path_reason { missing, ambiguous, out_of_range };

namespace detail {

struct path_failure {
    std::size_t depth;
    path_reason reason;
};

} // namespace detail

class path_error : public std::out_of_range {
public:
    path_error(std::size_t depth, path_reason reason)
        : path_error(detail::path_failure{depth, reason}) {}

    explicit path_error(detail::path_failure failure)
        : std::out_of_range(message(failure)), failure_(failure) {}

    [[nodiscard]] std::size_t depth() const noexcept { return failure_.depth; }

    [[nodiscard]] path_reason reason() const noexcept { return failure_.reason; }

private:
    static std::string message(detail::path_failure failure) {
        constexpr char const* names[] = {"missing", "ambiguous", "out_of_range"};
        return std::string("bq::path_error: ") + names[static_cast<int>(failure.reason)] +
               " Segment at depth " + std::to_string(failure.depth);
    }

    detail::path_failure failure_;
};

namespace detail {

template <class Key>
constexpr auto const& lookup_key(Key const& key) noexcept {
    return static_cast<std::unwrap_reference_t<Key> const&>(key);
}

template <class Children, class Key>
concept equal_range_lookup = requires(Children& children, Key const& key) {
    requires std::constructible_from<
        std::ranges::iterator_t<Children>,
        std::tuple_element_t<0, decltype(children.equal_range(lookup_key(key)))>>;
};

template <class Children, class Key>
concept contiguous_equal_range = equal_range_lookup<Children, Key> && requires(Children& children,
                                                                               Key const& key) {
    requires std::same_as<std::ranges::iterator_t<Children>,
                          std::tuple_element_t<0, decltype(children.equal_range(lookup_key(key)))>>;
};

template <class Children, class Key>
concept key_eq_lookup = requires(Children& children, Key const& key) {
    {
        children.key_eq()(std::ranges::begin(children)->first, lookup_key(key))
    } -> std::convertible_to<bool>;
};

template <class Iterator>
constexpr auto nth_position(Iterator first, std::ptrdiff_t size, std::ptrdiff_t index)
    -> std::expected<Iterator, path_reason> {
    if (index < -size || index >= size) {
        return std::unexpected(path_reason::out_of_range);
    }
    return first + (index < 0 ? index + size : index);
}

template <class Children, class Key>
constexpr auto matching_entries(Children& children, Key const& key)
    -> std::expected<decltype(children.equal_range(lookup_key(key))), path_reason> {
    auto const matches = children.equal_range(lookup_key(key));
    auto const& [first, last] = matches;
    if (first == last) {
        return std::unexpected(path_reason::missing);
    }
    return matches;
}

} // namespace detail

template <class Key>
class any_segment {
public:
    constexpr explicit any_segment(Key key) : key_(std::move(key)) {}

    template <class Children>
        requires requires(Children& children, Key const& key) {
            children.find(detail::lookup_key(key));
        }
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
        auto const found = children.find(detail::lookup_key(key_));
        if (found == std::ranges::end(children)) {
            return std::unexpected(path_reason::missing);
        }
        return found;
    }

private:
    Key key_;
};

template <class Key>
[[nodiscard]] constexpr any_segment<std::decay_t<Key>> any(Key&& key) {
    return any_segment<std::decay_t<Key>>(std::forward<Key>(key));
}

template <class Key>
class single_segment {
public:
    constexpr explicit single_segment(Key key) : key_(std::move(key)) {}

    template <detail::equal_range_lookup<Key> Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
        using iterator = std::ranges::iterator_t<Children>;
        return detail::matching_entries(children, key_)
            .and_then([](auto matches) -> std::expected<iterator, path_reason> {
                auto [first, last] = matches;
                if (std::next(first) != last) {
                    return std::unexpected(path_reason::ambiguous);
                }
                return iterator(first);
            });
    }

private:
    Key key_;
};

template <class Key>
[[nodiscard]] constexpr single_segment<std::decay_t<Key>> single(Key&& key) {
    return single_segment<std::decay_t<Key>>(std::forward<Key>(key));
}

class nth_segment {
public:
    constexpr explicit nth_segment(std::ptrdiff_t index) noexcept : index_(index) {}

    template <std::ranges::random_access_range Children>
        requires std::ranges::sized_range<Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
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
class nth_key_segment {
public:
    constexpr nth_key_segment(Key key, std::ptrdiff_t index)
        : key_(std::move(key)), index_(index) {}

    template <std::ranges::random_access_range Children>
        requires detail::contiguous_equal_range<Children, Key> ||
                 (detail::equal_range_lookup<Children, Key> && detail::key_eq_lookup<Children, Key>)
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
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
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
        if (index_ == 0 || index_ == -1) {
            return first_or_last_match(children);
        }
        auto const matches = [&, equal = children.key_eq()](auto const& entry) {
            return static_cast<bool>(equal(entry.first, detail::lookup_key(key_)));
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
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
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
    static constexpr std::expected<Iterator, path_reason>
    nth_match(Iterator first, Iterator last, std::ptrdiff_t match_index, Matches const& matches) {
        std::ptrdiff_t seen = 0;
        for (; first != last; ++first) {
            if (matches(*first) && seen++ == match_index) {
                return first;
            }
        }
        return std::unexpected(seen == 0 ? path_reason::missing : path_reason::out_of_range);
    }

    Key key_;
    std::ptrdiff_t index_;
};

template <class Key>
[[nodiscard]] constexpr nth_key_segment<std::decay_t<Key>> nth(Key&& key, std::ptrdiff_t index) {
    return nth_key_segment<std::decay_t<Key>>(std::forward<Key>(key), index);
}

template <class... Segments>
    requires(sizeof...(Segments) > 0)
class path {
public:
    constexpr explicit path(Segments... segments) : segments_(std::move(segments)...) {}

    [[nodiscard]] constexpr std::tuple<Segments...> const& segments() const noexcept {
        return segments_;
    }

private:
    std::tuple<Segments...> segments_;
};

namespace detail {

template <class T>
inline constexpr bool is_segment = false;

template <class Key>
inline constexpr bool is_segment<any_segment<Key>> = true;

template <class Key>
inline constexpr bool is_segment<single_segment<Key>> = true;

template <class Key>
inline constexpr bool is_segment<nth_key_segment<Key>> = true;

template <>
inline constexpr bool is_segment<nth_segment> = true;

template <class T>
concept segment = is_segment<T>;

template <class T>
inline constexpr bool is_path = false;

template <class... Segments>
inline constexpr bool is_path<path<Segments...>> = true;

template <class T>
concept path_like = segment<T> || is_path<T>;

template <class P>
constexpr auto const& as_path(P const& p) noexcept {
    return p;
}

template <segment S>
constexpr path<S> as_path(S const& s) {
    return path<S>(s);
}

template <class... Segments>
constexpr path<Segments...> make_path(std::tuple<Segments...> segments) {
    return std::make_from_tuple<path<Segments...>>(std::move(segments));
}

} // namespace detail

template <detail::path_like Lhs, detail::path_like Rhs>
[[nodiscard]] constexpr auto operator/(Lhs const& lhs, Rhs const& rhs) {
    return detail::make_path(
        std::tuple_cat(detail::as_path(lhs).segments(), detail::as_path(rhs).segments()));
}

namespace detail {

template <class Segment, class Children>
concept selects_in =
    requires(Segment const& segment, Children& children) { segment.select(children); };

template <class Path, class Children>
inline constexpr bool selects_all_in = false;

template <class... Segments, class Children>
inline constexpr bool selects_all_in<path<Segments...>, Children> =
    (selects_in<Segments, Children> && ...);

template <class P, class Children>
concept path_for =
    path_like<P> &&
    selects_all_in<std::remove_cvref_t<decltype(as_path(std::declval<P const&>()))>, Children>;

template <class Tree, class Iterator>
constexpr Tree& entry_tree(Iterator it) noexcept {
    if constexpr (requires { (*it).second; }) {
        return (*it).second;
    } else {
        return *it;
    }
}

template <class Tree, class... Segments>
constexpr std::expected<Tree*, path_failure> resolve(Tree& root, path<Segments...> const& p) {
    Tree* current = &root;
    path_failure failure{};
    bool const found = [&]<std::size_t... Depth>(std::index_sequence<Depth...>) {
        auto resolve_segment = [&](std::size_t depth, auto const& segment) {
            auto const selected = segment.select(current->children());
            if (!selected) {
                failure = {depth, selected.error()};
                return false;
            }
            current = &entry_tree<Tree>(*selected);
            return true;
        };
        return (resolve_segment(Depth, std::get<Depth>(p.segments())) && ...);
    }(std::index_sequence_for<Segments...>{});
    if (!found) {
        return std::unexpected(failure);
    }
    return current;
}

} // namespace detail

} // namespace bq
