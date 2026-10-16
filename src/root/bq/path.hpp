#pragma once

#include <bq/detail/config.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq {

enum class path_reason { missing, ambiguous, out_of_range, exists };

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
        constexpr char const* names[] = {"missing", "ambiguous", "out_of_range", "exists"};
        return std::string("bq::path_error: ") + names[static_cast<int>(failure.reason)] +
               " at depth " + std::to_string(failure.depth);
    }

    detail::path_failure failure_;
};

namespace detail {

template <class T>
concept character = std::same_as<std::remove_cv_t<T>, char> ||
                    std::same_as<std::remove_cv_t<T>, wchar_t> ||
                    std::same_as<std::remove_cv_t<T>, char8_t> ||
                    std::same_as<std::remove_cv_t<T>, char16_t> ||
                    std::same_as<std::remove_cv_t<T>, char32_t>;

template <class T>
concept character_array = std::is_bounded_array_v<std::remove_reference_t<T>> &&
                          character<std::remove_extent_t<std::remove_reference_t<T>>>;

template <class T>
concept character_pointer = std::is_pointer_v<std::remove_cvref_t<T>> &&
                            character<std::remove_pointer_t<std::remove_cvref_t<T>>>;

template <class T>
struct segment_key {
    using type = std::decay_t<T>;
};

template <character_array T>
struct segment_key<T> {
    using type = std::basic_string_view<std::remove_cv_t<std::remove_extent_t<std::remove_reference_t<T>>>>;
};

template <character_pointer T>
struct segment_key<T> {
    using type = std::basic_string_view<std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>>;
};

template <class T>
using segment_key_t = segment_key<T>::type;

template <class T>
constexpr segment_key_t<T> make_segment_key(T&& key) {
    if constexpr (character_array<T>) {
        using char_type = segment_key_t<T>::value_type;
        return segment_key_t<T>(std::ranges::begin(key), std::ranges::find(key, char_type{}));
    } else if constexpr (character_pointer<T>) {
        return segment_key_t<T>(key);
    } else {
        return std::forward<T>(key);
    }
}

template <class T>
inline constexpr bool is_text_key = false;

template <class CharT, class Traits>
inline constexpr bool is_text_key<std::basic_string_view<CharT, Traits>> = true;

template <class CharT, class Traits, class Allocator>
inline constexpr bool is_text_key<std::basic_string<CharT, Traits, Allocator>> = true;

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
    -> std::expected<decltype(children.equal_range(lookup_key_in<Children>(key))), path_reason> {
    auto const matches = children.equal_range(lookup_key_in<Children>(key));
    auto const& [first, last] = matches;
    if (first == last) {
        return std::unexpected(path_reason::missing);
    }
    return matches;
}

enum class children_end { front, back };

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
concept insertable =
    (End == children_end::back && !std::same_as<Key, no_key> && hinted_order<Children> &&
     entry_key_for<Children, Key>) ||
    (sequence_ordered<Children> &&
     (map_like<Children> ? entry_key_for<Children, Key> : std::same_as<Key, no_key>));

template <class Children, class Key>
constexpr decltype(auto) entry_key(Key const& key) {
    if constexpr (std::same_as<Key, no_key>) {
        return typename Children::key_type{};
    } else {
        return key;
    }
}

template <children_end End, class Children, class Key, class Tree>
constexpr std::ranges::iterator_t<Children> insert_entry(Children& children, Key const& key,
                                                         Tree&& tree) {
    auto const position =
        End == children_end::back ? std::ranges::end(children) : std::ranges::begin(children);
    if constexpr (!map_like<Children>) {
        return children.emplace(position, std::forward<Tree>(tree));
    } else if constexpr (sequence_ordered<Children>) {
        auto inserted =
            children.emplace(position, entry_key<Children>(key), std::forward<Tree>(tree));
        if constexpr (requires { inserted.second; }) {
            return inserted.first;
        } else {
            return inserted;
        }
    } else {
        return children.emplace_hint(position, entry_key<Children>(key), std::forward<Tree>(tree));
    }
}

template <class Key>
class appending_key_segment {
public:
    constexpr explicit appending_key_segment(Key key) : key_(std::move(key)) {}

    template <insertable<std::unwrap_reference_t<Key>, children_end::back> Children, class Tree>
    constexpr auto insert(Children& children, Tree&& tree) const {
        return insert_entry<children_end::back>(children, lookup_key(key_),
                                                std::forward<Tree>(tree));
    }

protected:
    Key key_;
};

} // namespace detail

template <class Key>
class any_segment : public detail::appending_key_segment<Key> {
public:
    using detail::appending_key_segment<Key>::appending_key_segment;

    template <class Children>
        requires requires(Children& children, Key const& key) {
            children.find(detail::lookup_key_in<Children>(key));
        }
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
        auto const found = children.find(detail::lookup_key_in<Children>(this->key_));
        if (found == std::ranges::end(children)) {
            return std::unexpected(path_reason::missing);
        }
        return found;
    }
};

template <class Key>
[[nodiscard]] constexpr any_segment<detail::segment_key_t<Key>> any(Key&& key) {
    return any_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
}

template <class Key>
class single_segment : public detail::appending_key_segment<Key> {
public:
    using detail::appending_key_segment<Key>::appending_key_segment;

    template <detail::equal_range_lookup<Key> Children>
    constexpr auto select(Children& children) const
        -> std::expected<std::ranges::iterator_t<Children>, path_reason> {
        using iterator = std::ranges::iterator_t<Children>;
        return detail::matching_entries(children, this->key_)
            .and_then([](auto matches) -> std::expected<iterator, path_reason> {
                auto [first, last] = matches;
                if (std::next(first) != last) {
                    return std::unexpected(path_reason::ambiguous);
                }
                return iterator(first);
            });
    }
};

template <class Key>
[[nodiscard]] constexpr single_segment<detail::segment_key_t<Key>> single(Key&& key) {
    return single_segment<detail::segment_key_t<Key>>(detail::make_segment_key(std::forward<Key>(key)));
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
[[nodiscard]] constexpr nth_key_segment<detail::segment_key_t<Key>> nth(Key&& key,
                                                                      std::ptrdiff_t index) {
    return nth_key_segment<detail::segment_key_t<Key>>(
        detail::make_segment_key(std::forward<Key>(key)), index);
}

namespace detail {

template <class Key, children_end End>
class creating_segment {
public:
    constexpr creating_segment()
        requires std::same_as<Key, no_key>
    = default;

    constexpr explicit creating_segment(Key key) : key_(std::move(key)) {}

    template <insertable<std::unwrap_reference_t<Key>, End> Children>
    constexpr std::expected<void, path_reason> check_creation(Children& children) const {
        if constexpr (unique_keys<Children>) {
            if (children.find(lookup_key_in<Children>(entry_key<Children>(lookup_key(key_)))) !=
                std::ranges::end(children)) {
                return std::unexpected(path_reason::exists);
            }
        }
        return {};
    }

    template <insertable<std::unwrap_reference_t<Key>, End> Children, class Tree>
    constexpr auto insert(Children& children, Tree&& tree) const {
        return insert_entry<End>(children, lookup_key(key_), std::forward<Tree>(tree));
    }

private:
    BQ_NO_UNIQUE_ADDRESS Key key_{};
};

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

template <class... Segments>
    requires(sizeof...(Segments) > 0)
class path {
public:
    template <class... Args>
        requires(sizeof...(Args) == sizeof...(Segments) &&
                 (std::constructible_from<Segments, Args> && ...))
    constexpr explicit path(Args&&... segments) : segments_(std::forward<Args>(segments)...) {}

    [[nodiscard]] constexpr std::tuple<Segments...> const& segments() const& noexcept {
        return segments_;
    }

    [[nodiscard]] constexpr std::tuple<Segments...>&& segments() && noexcept {
        return std::move(segments_);
    }

private:
    std::tuple<Segments...> segments_;
};

template <class... Segments>
path(Segments...) -> path<Segments...>;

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

template <class Key, children_end End>
inline constexpr bool is_segment<creating_segment<Key, End>> = true;

template <class T>
inline constexpr bool is_creating_segment = false;

template <class Key, children_end End>
inline constexpr bool is_creating_segment<creating_segment<Key, End>> = true;

template <class T>
inline constexpr bool creates_on_miss = false;

template <class Key>
inline constexpr bool creates_on_miss<any_segment<Key>> = true;

template <class Key>
inline constexpr bool creates_on_miss<single_segment<Key>> = true;

template <class T>
inline constexpr bool is_locator = false;

template <class T>
concept segment = is_segment<T>;

template <class T>
inline constexpr bool is_path = false;

template <class... Segments>
inline constexpr bool is_path<path<Segments...>> = true;

template <class T>
concept path_like = segment<T> || is_path<T>;

template <class P>
constexpr auto const& segments_of(P const& p) noexcept {
    return p.segments();
}

template <segment S>
constexpr std::tuple<S const&> segments_of(S const& s) noexcept {
    return std::tie(s);
}

template <class P>
constexpr auto forward_segments(P&& p) noexcept {
    if constexpr (segment<std::remove_cvref_t<P>>) {
        return std::forward_as_tuple(std::forward<P>(p));
    } else {
        return std::apply(
            [](auto&&... segments) {
                return std::forward_as_tuple(std::forward<decltype(segments)>(segments)...);
            },
            std::forward<P>(p).segments());
    }
}

template <class... Segments>
constexpr auto make_path(std::tuple<Segments...>&& segments) {
    return std::apply(
        [](auto&&... segments) {
            return path<std::remove_cvref_t<decltype(segments)>...>(
                std::forward<decltype(segments)>(segments)...);
        },
        std::move(segments));
}

} // namespace detail

template <class Lhs, class Rhs>
    requires detail::path_like<std::remove_cvref_t<Lhs>> &&
             detail::path_like<std::remove_cvref_t<Rhs>>
[[nodiscard]] constexpr auto operator/(Lhs&& lhs, Rhs&& rhs) {
    return detail::make_path(std::tuple_cat(detail::forward_segments(std::forward<Lhs>(lhs)),
                                            detail::forward_segments(std::forward<Rhs>(rhs))));
}

namespace detail {

template <class Segment, class Children>
concept selects_in =
    requires(Segment const& segment, Children& children) { segment.select(children); };

struct locator_access {
    template <class Locator, class Children>
    static constexpr bool resolves_in = Locator::template resolves_in<Children>;

    template <class Locator, class Visit>
    static constexpr bool for_each_component(Locator const& locator, std::size_t offset,
                                             Visit&& visit) {
        return locator.for_each_component(offset, std::forward<Visit>(visit));
    }

    template <class Locator>
    static constexpr std::size_t depth_at(Locator const& locator, std::size_t offset) {
        return locator.depth_at(offset);
    }
};

template <class Locator, class Children>
concept locator_in = is_locator<Locator> && locator_access::resolves_in<Locator, Children>;

template <class Segment, class Children>
concept resolves_in = selects_in<Segment, Children> || locator_in<Segment, Children>;

template <class Segments, class Children>
inline constexpr bool selects_all_in = false;

template <class... Segments, class Children>
inline constexpr bool selects_all_in<std::tuple<Segments...>, Children> =
    (resolves_in<std::remove_cvref_t<Segments>, Children> && ...);

template <class P, class Children>
concept path_for =
    path_like<P> &&
    selects_all_in<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>, Children>;

template <class Segment, class Children>
concept creates_in =
    requires(Segment const& segment, Children& children) { segment.check_creation(children); };

template <class Children>
struct child_tree {
    using type = std::ranges::range_value_t<Children>;
};

template <map_like Children>
struct child_tree<Children> {
    using type = Children::mapped_type;
};

template <class Segment, class Children>
concept inserts_in = requires(Segment const& segment, Children& children,
                              typename child_tree<Children>::type&& tree) {
    segment.insert(children, std::move(tree));
};

template <class Segment, class Children>
concept subscripts_in =
    creates_in<Segment, Children> ||
    (selects_in<Segment, Children> && (!creates_on_miss<Segment> || inserts_in<Segment, Children>));

template <class Segments, class Children>
inline constexpr bool subscripts_all_in = false;

template <class... Segments, class Children>
inline constexpr bool subscripts_all_in<std::tuple<Segments...>, Children> =
    ((subscripts_in<std::remove_cvref_t<Segments>, Children> ||
      locator_in<std::remove_cvref_t<Segments>, Children>) &&
     ...);

template <class P, class Children>
concept creating_path_for =
    path_like<P> &&
    subscripts_all_in<std::remove_cvref_t<decltype(segments_of(std::declval<P const&>()))>, Children>;

template <class Tree, class Iterator>
constexpr Tree& entry_tree(Iterator it) noexcept {
    if constexpr (requires { (*it).second; }) {
        return (*it).second;
    } else {
        return *it;
    }
}

inline constexpr std::size_t no_component = static_cast<std::size_t>(-1);

template <class Segment>
constexpr std::size_t logical_length(Segment const& s) {
    if constexpr (is_locator<Segment>) {
        return locator_access::depth_at(s, no_component) + 1;
    } else {
        return 1;
    }
}

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p) {
    return [&]<std::size_t... Before>(std::index_sequence<Before...>) {
        return (std::size_t{0} + ... + logical_length(std::get<Before>(p)));
    }(std::make_index_sequence<Index>{});
}

template <std::size_t Index, class... Segments>
constexpr std::size_t logical_depth(std::tuple<Segments...> const& p, std::size_t offset) {
    using current = std::remove_cvref_t<std::tuple_element_t<Index, std::tuple<Segments...>>>;
    if constexpr (is_locator<current>) {
        return logical_depth<Index>(p) + locator_access::depth_at(std::get<Index>(p), offset);
    } else {
        return logical_depth<Index>(p);
    }
}

template <std::size_t Index, class Tree, class... Segments, class Visit>
constexpr bool for_each_selection(std::tuple<Segments...> const& p, std::size_t offset,
                                  Visit&& visit) {
    auto const& s = std::get<Index>(p);
    if constexpr (is_locator<std::remove_cvref_t<decltype(s)>>) {
        return locator_access::for_each_component(s, offset, std::forward<Visit>(visit));
    } else {
        return visit(s, 0, no_component);
    }
}

template <std::size_t Count, class Tree, class... Segments>
constexpr std::expected<Tree*, path_failure> resolve_prefix(Tree& root,
                                                            std::tuple<Segments...> const& p) {
    Tree* current = &root;
    path_failure failure{};
    bool const found = [&]<std::size_t... Index>(std::index_sequence<Index...>) {
        [[maybe_unused]] auto resolve_segment = [&]<std::size_t I>() {
            return for_each_selection<I, Tree>(
                p, 0, [&](auto const& segment, std::size_t offset, std::size_t) {
                    auto const selected = segment.select(current->children());
                    if (!selected) {
                        failure = {logical_depth<I>(p, offset), selected.error()};
                        return false;
                    }
                    current = &entry_tree<Tree>(*selected);
                    return true;
                });
        };
        return (resolve_segment.template operator()<Index>() && ...);
    }(std::make_index_sequence<Count>{});
    if (!found) {
        return std::unexpected(failure);
    }
    return current;
}

template <class Tree, class... Segments>
constexpr std::expected<Tree*, path_failure> resolve(Tree& root,
                                                     std::tuple<Segments...> const& p) {
    return resolve_prefix<sizeof...(Segments)>(root, p);
}

template <class Tree, class... Segments>
constexpr bool erase(Tree& root, std::tuple<Segments...> const& p) {
    constexpr auto last = sizeof...(Segments) - 1;
    auto const parent = resolve_prefix<last>(root, p);
    if (!parent) {
        return false;
    }
    Tree* current = *parent;
    return for_each_selection<last, Tree>(
        p, 0, [&](auto const& segment, std::size_t, std::size_t next) {
            auto& children = current->children();
            auto const selected = segment.select(children);
            if (!selected) {
                return false;
            }
            if (next == no_component) {
                children.erase(*selected);
            } else {
                current = &entry_tree<Tree>(*selected);
            }
            return true;
        });
}

template <class Tree>
constexpr Tree detached_child(Tree& parent) {
    if constexpr (requires { Tree(parent.get_allocator()); }) {
        return Tree(parent.get_allocator());
    } else {
        return Tree();
    }
}

template <class Segment, class Children, class Depth>
constexpr auto select_existing_or_new(Segment const& segment, Children& children, Depth depth)
    -> std::optional<std::ranges::iterator_t<Children>> {
    if constexpr (is_creating_segment<Segment>) {
        if (auto const checked = segment.check_creation(children); !checked) {
            throw path_error(depth(), checked.error());
        }
        return std::nullopt;
    } else {
        auto const selected = segment.select(children);
        if (selected) {
            return *selected;
        }
        if (selected.error() == path_reason::missing && inserts_in<Segment, Children>) {
            return std::nullopt;
        }
        throw path_error(depth(), selected.error());
    }
}

template <std::size_t Index, class Tree, class... Segments>
constexpr void build_chain(Tree& current, std::tuple<Segments...> const& p,
                           std::size_t offset = 0) {
    if constexpr (Index < sizeof...(Segments)) {
        Tree* tip = &current;
        bool const built = for_each_selection<Index, Tree>(
            p, offset, [&](auto const& segment, std::size_t component, std::size_t) {
                auto& children = tip->children();
                select_existing_or_new(segment, children,
                                       [&] { return logical_depth<Index>(p, component); });
                if constexpr (inserts_in<std::remove_cvref_t<decltype(segment)>,
                                         std::remove_reference_t<decltype(children)>>) {
                    tip = &entry_tree<Tree>(segment.insert(children, detached_child(*tip)));
                    return true;
                } else {
                    return false;
                }
            });
        if (built) {
            build_chain<Index + 1>(*tip, p);
        }
    }
}

template <class Tree>
constexpr Tree* chain_end(Tree* tree) {
    while (!std::ranges::empty(tree->children())) {
        tree = &entry_tree<Tree>(std::ranges::begin(tree->children()));
    }
    return tree;
}

template <std::size_t Index = 0, class Tree, class... Segments>
constexpr Tree* resolve_or_create(Tree& current, std::tuple<Segments...> const& p) {
    if constexpr (Index == sizeof...(Segments)) {
        return &current;
    } else {
        Tree* tip = &current;
        Tree* created = nullptr;
        for_each_selection<Index, Tree>(
            p, 0, [&](auto const& segment, std::size_t component, std::size_t next) {
                auto& children = tip->children();
                auto const located = select_existing_or_new(
                    segment, children, [&] { return logical_depth<Index>(p, component); });
                if constexpr (inserts_in<std::remove_cvref_t<decltype(segment)>,
                                         std::remove_reference_t<decltype(children)>>) {
                    if (!located) {
                        auto chain = detached_child(*tip);
                        if (next == no_component) {
                            build_chain<Index + 1>(chain, p);
                        } else {
                            build_chain<Index>(chain, p, next);
                        }
                        // Children may relocate elements on move, so pointers into the chain
                        // are stale; a new chain has one Entry per level.
                        created = chain_end(
                            &entry_tree<Tree>(segment.insert(children, std::move(chain))));
                        return false;
                    }
                }
                tip = &entry_tree<Tree>(*located);
                return true;
            });
        if (created) {
            return created;
        }
        return resolve_or_create<Index + 1>(*tip, p);
    }
}

} // namespace detail

} // namespace bq
