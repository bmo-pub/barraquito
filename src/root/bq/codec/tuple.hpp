#pragma once

#include <bq/tree.hpp>

#include <concepts>
#include <expected>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>

namespace bq::detail::tuple_codec {

template <class Children>
concept positional_children =
    std::ranges::forward_range<Children> && std::ranges::sized_range<Children> &&
    sequence_ordered<Children> &&
    (!map_like<Children> || (std::default_initializable<typename Children::key_type> &&
                             std::equality_comparable<typename Children::key_type>));

template <class Tree>
concept readable_tree =
    std::default_initializable<typename std::remove_cvref_t<Tree>::payload_type> &&
    requires(std::remove_cvref_t<Tree> const& source) {
        { source.payload().empty() } -> std::convertible_to<bool>;
    } && positional_children<typename std::remove_cvref_t<Tree>::children_type>;

template <class Tree, class T>
concept decodable_element = !std::is_reference_v<T> && detail::decodable<Tree&&, T> &&
                            std::constructible_from<T, detail::decoded_t<Tree&&, T>>;

template <class Tree, std::size_t Count>
concept writable_tree = readable_tree<Tree> && std::is_nothrow_swappable_v<Tree> &&
                        requires(Tree& target) { Tree(target.get_allocator()); } &&
                        insertable<typename Tree::children_type, no_key, children_end::back> &&
                        (Count < 2 || !unique_keys<typename Tree::children_type>);

inline constexpr auto invalid_structure =
    std::unexpected(conversion_failure{conversion_reason::invalid_structure});

template <class Tree>
bool valid_shape(Tree& source, std::size_t count) {
    if (!source.payload().empty() || std::ranges::size(source.children()) != count) {
        return false;
    }
    if constexpr (map_like<typename std::remove_cvref_t<Tree>::children_type>) {
        for (auto const& entry : source.children()) {
            if (!(entry.first == typename std::remove_cvref_t<Tree>::children_type::key_type{})) {
                return false;
            }
        }
    }
    return true;
}

template <class Tree, class Iterator>
auto decode_elements(Iterator&) -> std::expected<std::tuple<>, conversion_failure> {
    return std::tuple<>{};
}

template <class Tree, class T, class... Rest, class Iterator>
auto decode_elements(Iterator& position)
    -> std::expected<std::tuple<T, Rest...>, conversion_failure> {
    auto first = detail::decode<T>(
        std::forward_like<Tree>(detail::entry_tree<std::remove_reference_t<Tree>>(position)));
    if (!first) {
        return std::unexpected(first.error());
    }
    ++position;
    auto tail = decode_elements<Tree, Rest...>(position);
    if (!tail) {
        return std::unexpected(tail.error());
    }
    return std::tuple_cat(std::tuple<T>(std::move(*first)), std::move(*tail));
}

template <class Tree, class... T>
auto decode(Tree&& source) -> std::expected<std::tuple<T...>, conversion_failure> {
    if (!valid_shape(source, sizeof...(T))) {
        return invalid_structure;
    }
    auto position = std::ranges::begin(source.children());
    return decode_elements<Tree, T...>(position);
}

template <class Tree, class Value, std::size_t... Indices>
constexpr bool encodable_elements(std::index_sequence<Indices...>) {
    return ((!std::is_reference_v<std::tuple_element_t<Indices, std::remove_cvref_t<Value>>> &&
             detail::encodable<Tree, decltype(std::get<Indices>(std::declval<Value>()))>) &&
            ...);
}

template <class Tree, class Value>
concept encodable_value =
    writable_tree<Tree, std::tuple_size_v<std::remove_cvref_t<Value>>> &&
    encodable_elements<Tree, Value>(
        std::make_index_sequence<std::tuple_size_v<std::remove_cvref_t<Value>>>{});

template <class Tree, class Value>
auto encode(Tree& target, Value&& value) -> std::expected<void, conversion_failure> {
    Tree staged(target.get_allocator());
    std::expected<void, conversion_failure> result;
    auto add = [&](auto&& element) {
        if (result) {
            auto& child = staged[append()];
            result = detail::encode(child, std::forward<decltype(element)>(element));
        }
    };
    std::apply([&](auto&&... elements) { (add(std::forward<decltype(elements)>(elements)), ...); },
               std::forward<Value>(value));
    if (result) {
        swap(target, staged);
    }
    return result;
}

} // namespace bq::detail::tuple_codec

namespace bq {

template <class Tree, class... T>
    requires detail::tuple_codec::readable_tree<Tree> &&
             (detail::tuple_codec::decodable_element<Tree, T> && ...)
auto decode_tree(Tree&& source, type_tag<std::tuple<T...>>)
    -> std::expected<std::tuple<T...>, conversion_failure> {
    return detail::tuple_codec::decode<Tree, T...>(std::forward<Tree>(source));
}

template <class Tree, class First, class Second>
    requires detail::tuple_codec::readable_tree<Tree> &&
             detail::tuple_codec::decodable_element<Tree, First> &&
             detail::tuple_codec::decodable_element<Tree, Second>
auto decode_tree(Tree&& source, type_tag<std::pair<First, Second>>)
    -> std::expected<std::pair<First, Second>, conversion_failure> {
    auto elements = detail::tuple_codec::decode<Tree, First, Second>(std::forward<Tree>(source));
    if (!elements) {
        return std::unexpected(elements.error());
    }
    return std::make_from_tuple<std::pair<First, Second>>(std::move(*elements));
}

template <class Tree, class... T>
    requires detail::tuple_codec::encodable_value<Tree, std::tuple<T...>&>
auto encode_tree(Tree& target, std::tuple<T...>& value) -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, value);
}

template <class Tree, class... T>
    requires detail::tuple_codec::encodable_value<Tree, std::tuple<T...> const&>
auto encode_tree(Tree& target, std::tuple<T...> const& value)
    -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, value);
}

template <class Tree, class... T>
    requires detail::tuple_codec::encodable_value<Tree, std::tuple<T...>&&>
auto encode_tree(Tree& target, std::tuple<T...>&& value)
    -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, std::move(value));
}

template <class Tree, class First, class Second>
    requires detail::tuple_codec::encodable_value<Tree, std::pair<First, Second>&>
auto encode_tree(Tree& target, std::pair<First, Second>& value)
    -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, value);
}

template <class Tree, class First, class Second>
    requires detail::tuple_codec::encodable_value<Tree, std::pair<First, Second> const&>
auto encode_tree(Tree& target, std::pair<First, Second> const& value)
    -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, value);
}

template <class Tree, class First, class Second>
    requires detail::tuple_codec::encodable_value<Tree, std::pair<First, Second>&&>
auto encode_tree(Tree& target, std::pair<First, Second>&& value)
    -> std::expected<void, conversion_failure> {
    return detail::tuple_codec::encode(target, std::move(value));
}

} // namespace bq
