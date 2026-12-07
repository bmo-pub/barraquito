#pragma once

#include <bq/detail/segment_base.hpp>
#include <bq/detail/segment_key.hpp>
#include <bq/ordered_multimap.hpp>
#include <bq/segment/any.hpp>
#include <bq/segment/nth.hpp>
#include <bq/segment/single.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bq {

template <class Node>
class view_children;

class locator_syntax_error : public std::invalid_argument {
public:
    explicit locator_syntax_error(std::size_t offset)
        : std::invalid_argument("bq::locator_syntax_error: invalid locator text at offset " +
                                std::to_string(offset)),
          offset_(offset) {}

    [[nodiscard]] std::size_t offset() const noexcept { return offset_; }

private:
    std::size_t offset_;
};

namespace detail {

template <class CharT>
constexpr std::ptrdiff_t locator_index(std::basic_string_view<CharT> digits, std::size_t offset) {
    using magnitude = std::make_unsigned_t<std::ptrdiff_t>;
    constexpr auto max = static_cast<magnitude>(std::numeric_limits<std::ptrdiff_t>::max());
    bool const negative = !digits.empty() && digits.front() == CharT('-');
    std::size_t position = negative ? 1 : 0;
    if (position == digits.size()) {
        throw locator_syntax_error(offset + position);
    }
    magnitude const limit = negative ? max + 1 : max;
    magnitude value = 0;
    for (; position < digits.size(); ++position) {
        auto const c = digits[position];
        if (c < CharT('0') || c > CharT('9')) {
            throw locator_syntax_error(offset + position);
        }
        auto const digit = static_cast<magnitude>(c - CharT('0'));
        if (value > (limit - digit) / 10) {
            throw locator_syntax_error(offset + position);
        }
        value = value * 10 + digit;
    }
    if (negative && value != 0) {
        return -static_cast<std::ptrdiff_t>(value - 1) - 1;
    }
    return static_cast<std::ptrdiff_t>(value);
}

// ADR 0006: `~0`, `~1`, `~2` and `~3` escape these characters in a Locator Key.
template <class CharT>
inline constexpr std::array<CharT, 4> escaped_characters{CharT('~'), CharT('/'), CharT('$'),
                                                         CharT('#')};

template <class CharT>
constexpr CharT decoded_escape(CharT code, std::size_t offset) {
    if (code < CharT('0') || code > CharT('3')) {
        throw locator_syntax_error(offset);
    }
    return escaped_characters<CharT>[static_cast<std::size_t>(code - CharT('0'))];
}

template <class CharT, class Key>
constexpr void append_escaped_key(std::basic_string<CharT>& text, Key const& key) {
    auto const& escaped = escaped_characters<CharT>;
    for (CharT const c : key) {
        if (auto const found = std::ranges::find(escaped, c); found != escaped.end()) {
            text += CharT('~');
            text += static_cast<CharT>(CharT('0') + (found - escaped.begin()));
        } else {
            text += c;
        }
    }
}

template <class CharT>
constexpr std::basic_string<CharT> decoded_key(std::basic_string_view<CharT> key,
                                               std::size_t offset) {
    std::basic_string<CharT> decoded;
    decoded.reserve(key.size());
    for (std::size_t position = 0; position < key.size(); ++position) {
        if (key[position] != CharT('~')) {
            decoded.push_back(key[position]);
        } else if (position + 1 == key.size()) {
            throw locator_syntax_error(offset + position);
        } else {
            decoded.push_back(decoded_escape(key[position + 1], offset + position));
            ++position;
        }
    }
    return decoded;
}

template <class CharT, class Select>
constexpr decltype(auto) with_locator_key(std::basic_string_view<CharT> key, std::size_t offset,
                                          Select&& select) {
    bool escaped = false;
    for (std::size_t position = 0; position < key.size(); ++position) {
        if (key[position] == CharT('$')) {
            throw locator_syntax_error(offset + position);
        }
        escaped = escaped || key[position] == CharT('~');
    }
    if (escaped) {
        return std::forward<Select>(select)(decoded_key(key, offset));
    }
    return std::forward<Select>(select)(key);
}

template <class Text>
inline constexpr bool locator_text = false;

template <character CharT>
inline constexpr bool locator_text<std::basic_string_view<CharT>> = true;

template <character CharT, class Allocator>
inline constexpr bool locator_text<std::basic_string<CharT, std::char_traits<CharT>, Allocator>> =
    true;

template <class Key, class CharT>
inline constexpr bool owned_string_key_of = false;

template <class CharT, class Allocator>
inline constexpr bool
    owned_string_key_of<std::basic_string<CharT, std::char_traits<CharT>, Allocator>, CharT> = true;

template <class Key, class CharT>
inline constexpr bool string_key_of = owned_string_key_of<Key, CharT>;

template <class CharT>
inline constexpr bool string_key_of<std::basic_string_view<CharT>, CharT> = true;

template <class Children, class CharT>
inline constexpr bool locator_forest = false;

// Creating Children must own their Keys: a borrowed Key would point into the Locator text.
template <class Key, class Mapped, class Hash, class KeyEqual, class Allocator,
          template <class, class> class OrderContainer, std::size_t IndexThreshold, bool UniqueKeys,
          class CharT>
inline constexpr bool locator_forest<ordered::table<Key, Mapped, Hash, KeyEqual, Allocator,
                                                    OrderContainer, IndexThreshold, UniqueKeys>,
                                     CharT> = owned_string_key_of<Key, CharT>;

template <class Node, class CharT>
inline constexpr bool locator_forest<view_children<Node>, CharT> =
    string_key_of<typename view_children<Node>::key_type, CharT>;

template <class CharT, class Visitor>
constexpr decltype(auto) visit_locator_component(std::basic_string_view<CharT> text,
                                                 std::size_t offset, Visitor&& visitor) {
    auto const end = text.find(CharT('/'), offset);
    auto const component = text.substr(offset, end == text.npos ? text.npos : end - offset);
    if (!component.empty() && component.front() == CharT('$')) {
        return std::forward<Visitor>(visitor)(nth(locator_index(component.substr(1), offset + 1)),
                                              end);
    }
    auto const selector = component.find(CharT('#'));
    auto const key = component.substr(0, selector);
    if (selector == component.npos) {
        return with_locator_key(key, offset, [&](auto&& k) -> decltype(auto) {
            return std::forward<Visitor>(visitor)(single(std::forward<decltype(k)>(k)), end);
        });
    }
    auto const index = component.substr(selector + 1);
    if (index.empty()) {
        return with_locator_key(key, offset, [&](auto&& k) -> decltype(auto) {
            return std::forward<Visitor>(visitor)(any(std::forward<decltype(k)>(k)), end);
        });
    }
    return with_locator_key(key, offset, [&](auto&& k) -> decltype(auto) {
        return std::forward<Visitor>(visitor)(
            nth(std::forward<decltype(k)>(k), locator_index(index, offset + selector + 1)), end);
    });
}

template <class CharT, class Visit>
constexpr bool for_each_locator_component(std::basic_string_view<CharT> text, std::size_t offset,
                                          Visit&& visit) {
    for (;;) {
        auto const next = visit_locator_component(
            text, offset, [&](auto const& segment, std::size_t end) -> std::optional<std::size_t> {
                auto const following = end == text.npos ? end : end + 1;
                if (!visit(segment, offset, following)) {
                    return std::nullopt;
                }
                return following;
            });
        if (!next) {
            return false;
        }
        if (*next == text.npos) {
            return true;
        }
        offset = *next;
    }
}

} // namespace detail

template <class Text>
    requires detail::locator_text<Text>
class locator_segment : public detail::segment_base {
public:
    using char_type = Text::value_type;
    using view_type = std::basic_string_view<char_type>;

    constexpr explicit locator_segment(Text text) : text_(std::move(text)) {}

    [[nodiscard]] constexpr view_type text() const noexcept { return view_type(text_); }

private:
    friend struct detail::segment_access;

    template <class, class Children>
    static constexpr bool resolves_in =
        detail::locator_forest<std::remove_cv_t<Children>, char_type>;

    template <class Visit>
    constexpr bool for_each_component(std::size_t offset, Visit&& visit) const {
        return detail::for_each_locator_component(text(), offset, std::forward<Visit>(visit));
    }

    constexpr std::size_t depth_at(std::size_t offset) const {
        return static_cast<std::size_t>(
            std::ranges::count(text().substr(0, offset), char_type('/')));
    }

    constexpr std::size_t length() const { return depth_at(text().size()) + 1; }

    Text text_;
};

namespace detail {

template <class Text>
concept locator_input = locator_text<segment_key_t<Text>>;

} // namespace detail

template <detail::locator_input Text>
[[nodiscard]] constexpr auto locator(Text&& text) {
    return locator_segment<detail::segment_key_t<Text>>(
        detail::make_segment_key(std::forward<Text>(text)));
}

namespace detail {

template <class CharT>
consteval locator_segment<std::basic_string_view<CharT>> validated_locator(CharT const* text,
                                                                           std::size_t size) {
    std::basic_string_view<CharT> const view(text, size);
    for_each_locator_component(view, 0, [](auto const&, std::size_t, std::size_t) { return true; });
    return locator_segment<std::basic_string_view<CharT>>(view);
}

} // namespace detail

namespace literals {

[[nodiscard]] consteval locator_segment<std::string_view> operator""_loc(char const* text,
                                                                         std::size_t size) {
    return detail::validated_locator(text, size);
}

[[nodiscard]] consteval locator_segment<std::wstring_view> operator""_loc(wchar_t const* text,
                                                                          std::size_t size) {
    return detail::validated_locator(text, size);
}

[[nodiscard]] consteval locator_segment<std::u8string_view> operator""_loc(char8_t const* text,
                                                                           std::size_t size) {
    return detail::validated_locator(text, size);
}

[[nodiscard]] consteval locator_segment<std::u16string_view> operator""_loc(char16_t const* text,
                                                                            std::size_t size) {
    return detail::validated_locator(text, size);
}

[[nodiscard]] consteval locator_segment<std::u32string_view> operator""_loc(char32_t const* text,
                                                                            std::size_t size) {
    return detail::validated_locator(text, size);
}

} // namespace literals

} // namespace bq
