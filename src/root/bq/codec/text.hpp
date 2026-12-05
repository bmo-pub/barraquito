#pragma once

#include <bq/codec/binary.hpp>
#include <bq/detail/character.hpp>

#include <cstring>
#include <memory>
#include <string>
#include <string_view>

namespace bq::detail::text_codec {

template <class C, std::size_t N>
std::basic_string_view<C> array_text(C const (&value)[N]) noexcept {
    return {value, N != 0 && value[N - 1] == C{} ? N - 1 : N};
}

} // namespace bq::detail::text_codec

namespace bq {

template <detail::flexarray_codec::byte_source_tree Tree, detail::character C>
auto decode_tree(Tree&& source, type_tag<C>) -> std::expected<C, conversion_failure> {
    return decode_tree(std::forward<Tree>(source), type_tag<bin<C>>{});
}

template <detail::flexarray_codec::byte_source_tree Tree, class C, class Traits, class Allocator>
    requires detail::character<C> && std::default_initializable<Allocator>
auto decode_tree(Tree&& source, type_tag<std::basic_string<C, Traits, Allocator>>)
    -> std::expected<std::basic_string<C, Traits, Allocator>, conversion_failure> {
    auto&& payload = source.payload();
    if (payload.size() % sizeof(C) != 0) {
        return detail::flexarray_codec::size_failure;
    }
    std::basic_string<C, Traits, Allocator> text(payload.size() / sizeof(C), C{});
    if (!text.empty()) {
        std::memcpy(text.data(), payload.data(), payload.size());
    }
    return text;
}

template <class Tree, class C, class Traits>
    requires detail::character<C> && detail::flexarray_codec::borrowable_tree_as<Tree&&, C const>
auto decode_tree(Tree&& source, type_tag<std::basic_string_view<C, Traits>>)
    -> std::expected<std::basic_string_view<C, Traits>, conversion_failure> {
    return detail::flexarray_codec::borrow<C const>(source.payload())
        .transform([](std::span<C const> borrowed) {
            return std::basic_string_view<C, Traits>(borrowed.data(), borrowed.size());
        });
}

template <detail::flexarray_codec::byte_tree Tree, class C, class Traits>
    requires detail::character<C>
auto encode_tree(Tree& target, std::basic_string_view<C, Traits> value)
    -> std::expected<void, conversion_failure> {
    target.payload().assign_range(std::as_bytes(std::span(value)));
    return {};
}

template <detail::flexarray_codec::byte_tree Tree, class C, class Traits, class Allocator>
    requires detail::character<C>
auto encode_tree(Tree& target, std::basic_string<C, Traits, Allocator> const& value)
    -> std::expected<void, conversion_failure> {
    return encode_tree(target, std::basic_string_view<C, Traits>(value));
}

template <detail::flexarray_codec::byte_tree Tree, class V>
    requires detail::character<std::remove_cvref_t<V>>
auto encode_tree(Tree& target, V&& value) -> std::expected<void, conversion_failure> {
    return encode_tree(target, bin<std::remove_cvref_t<V>>{value});
}

template <detail::flexarray_codec::byte_tree Tree, detail::character_array V>
auto encode_tree(Tree& target, V&& value) -> std::expected<void, conversion_failure> {
    return encode_tree(target, detail::text_codec::array_text(value));
}

template <detail::flexarray_codec::byte_tree Tree, detail::character_pointer V>
auto encode_tree(Tree& target, V&& value) -> std::expected<void, conversion_failure> {
    return encode_tree(target, std::basic_string_view(value));
}

} // namespace bq
