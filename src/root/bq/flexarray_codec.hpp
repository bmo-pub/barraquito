#pragma once

#include <bq/codec.hpp>
#include <bq/detail/character.hpp>
#include <bq/flexarray.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

namespace bq {

template <class T>
struct bin {
    T value;
};

template <class T>
bin(T) -> bin<T>;

namespace detail::flexarray_codec {

template <class P>
inline constexpr bool is_byte_owner = false;

template <class Tag, class Allocator>
inline constexpr bool is_byte_owner<bq::flexarray<std::byte, Tag, Allocator>> = true;

template <class P>
concept byte_owner = is_byte_owner<std::remove_cvref_t<P>>;

template <class P, class T>
concept borrowable_as =
    byte_owner<P> && std::is_lvalue_reference_v<P> && flexarray::element<std::remove_const_t<T>> &&
    (std::is_const_v<T> || !std::is_const_v<std::remove_reference_t<P>>);

inline conversion_failure failure_of(flexarray_cast_failure failure) noexcept {
    return {failure.reason == flexarray_cast_errc::insufficient_alignment
                ? conversion_reason::insufficient_alignment
                : conversion_reason::incompatible_size};
}

template <class Target, class Source>
auto cast(Source&& source) {
    return flexarray::checked_cast<Target>(std::forward<Source>(source))
        .transform_error(failure_of);
}

inline constexpr auto size_failure =
    std::unexpected(conversion_failure{conversion_reason::incompatible_size});

template <class T, std::size_t Extent = std::dynamic_extent, class P>
auto borrow(P& payload) -> std::expected<std::span<T, Extent>, conversion_failure> {
    if constexpr (Extent != std::dynamic_extent) {
        if (payload.size() % sizeof(T) != 0 || payload.size() / sizeof(T) != Extent) {
            return size_failure;
        }
    }
    return cast<flexarray_view<T>>(payload).transform(
        [](flexarray_view<T> view) { return std::span<T, Extent>(view.data(), view.size()); });
}

template <class V>
inline constexpr bool is_borrowed_handle = false;

template <class T, std::size_t Extent>
inline constexpr bool is_borrowed_handle<std::span<T, Extent>> =
    flexarray::element<std::remove_const_t<T>>;

template <class T, class Tag>
inline constexpr bool is_borrowed_handle<flexarray_view<T, Tag>> = true;

template <class T, class Tag, class Allocator>
inline constexpr bool is_borrowed_handle<flexarray_ref<T, Tag, Allocator>> = true;

template <class V>
concept borrowed_handle = is_borrowed_handle<std::remove_cvref_t<V>>;

template <class T, class... Types>
concept one_of = (std::same_as<T, Types> || ...);

template <class T>
concept floating_text =
    one_of<T, float, double, long double> && requires(char const* text, char* buffer, T& value) {
        std::from_chars(text, text, value);
        std::to_chars(buffer, buffer, value, std::chars_format::general);
    };

template <class T>
concept numeric_text =
    one_of<T, signed char, unsigned char, short, unsigned short, int, unsigned int, long,
           unsigned long, long long, unsigned long long, bool> ||
    floating_text<T>;

template <class C, std::size_t N>
std::basic_string_view<C> array_text(C const (&value)[N]) noexcept {
    return {value, N != 0 && value[N - 1] == C{} ? N - 1 : N};
}

inline constexpr std::size_t text_capacity = 64;

template <class Tag, class Allocator>
char const* text_begin(bq::flexarray<std::byte, Tag, Allocator> const& payload) noexcept {
    return reinterpret_cast<char const*>(payload.data());
}

inline constexpr auto invalid_text =
    std::unexpected(conversion_failure{conversion_reason::invalid_text});

inline constexpr auto out_of_range =
    std::unexpected(conversion_failure{conversion_reason::out_of_range});

inline bool equals_ignoring_case(std::string_view text, std::string_view lowercase) noexcept {
    return std::ranges::equal(text, lowercase, {}, [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    });
}

inline bool is_nan_char_sequence(std::string_view text) noexcept {
    return text.size() >= 2 && text.front() == '(' && text.back() == ')' &&
           std::ranges::all_of(text.substr(1, text.size() - 2), [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      c == '_';
           });
}

// libstdc++ hands long double infinity/NaN text to strtold, which reads past the range.
template <class T>
inline constexpr bool parses_nonfinite_text =
#if defined(__GLIBCXX__)
    std::same_as<T, long double>;
#else
    false;
#endif

template <class T>
std::optional<std::expected<T, conversion_failure>> parse_nonfinite(std::string_view text) {
    auto const negative = text.starts_with('-');
    auto const magnitude = text.substr(negative ? 1 : 0);
    if (magnitude.empty() || !std::string_view("iInN").contains(magnitude.front())) {
        return std::nullopt;
    }
    auto const sign = negative ? T(-1) : T(1);
    if (equals_ignoring_case(magnitude, "inf") || equals_ignoring_case(magnitude, "infinity")) {
        return sign * std::numeric_limits<T>::infinity();
    }
    if (equals_ignoring_case(magnitude.substr(0, 3), "nan") &&
        (magnitude.size() == 3 || is_nan_char_sequence(magnitude.substr(3)))) {
        return std::copysign(std::numeric_limits<T>::quiet_NaN(), sign);
    }
    return invalid_text;
}

template <numeric_text T, class Tag, class Allocator>
std::expected<T, conversion_failure>
parse(bq::flexarray<std::byte, Tag, Allocator> const& payload) {
    auto const text = std::string_view(text_begin(payload), payload.size());
    if constexpr (std::same_as<T, bool>) {
        if (text == "true" || text == "false") {
            return text == "true";
        }
        return invalid_text;
    } else {
        if constexpr (parses_nonfinite_text<T>) {
            if (auto nonfinite = parse_nonfinite<T>(text)) {
                return *nonfinite;
            }
        }
        T value{};
        auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error == std::errc::invalid_argument || end != text.data() + text.size()) {
            return invalid_text;
        }
        if (error == std::errc::result_out_of_range) {
            return out_of_range;
        }
        return value;
    }
}

template <numeric_text T, class Tag, class Allocator>
void format(bq::flexarray<std::byte, Tag, Allocator>& payload, T value) {
    if constexpr (std::same_as<T, bool>) {
        auto const text = std::string_view(value ? "true" : "false");
        payload.assign_range(std::as_bytes(std::span(text)));
    } else {
        char text[text_capacity];
        auto const end =
            [&] {
                if constexpr (floating_text<T>) {
                    return std::to_chars(std::begin(text), std::end(text), value,
                                         std::chars_format::general);
                } else {
                    return std::to_chars(std::begin(text), std::end(text), value);
                }
            }()
                .ptr;
        payload.assign_range(std::as_bytes(std::span(text, end)));
    }
}

template <byte_owner P, detail::flexarray::element T>
auto decode_bytes(P&& payload, type_tag<bin<T>>) -> std::expected<T, conversion_failure> {
    if (payload.size() != sizeof(T)) {
        return size_failure;
    }
    alignas(T) std::byte buffer[sizeof(T)];
    std::memcpy(buffer, payload.data(), sizeof(T));
    return *detail::flexarray::start_lifetimes<T>(buffer, 1);
}

template <class T, class P>
    requires borrowable_as<P, T>
auto decode_bytes(P&& payload, type_tag<bin<T&>>)
    -> std::expected<std::reference_wrapper<T>, conversion_failure> {
    return borrow<T, 1>(payload).transform(
        [](std::span<T, 1> borrowed) { return std::ref(borrowed.front()); });
}

template <class T, class P>
    requires borrowable_as<P, T>
auto decode_bytes(P&& payload, type_tag<T&>)
    -> std::expected<std::reference_wrapper<T>, conversion_failure> {
    return decode_bytes(payload, type_tag<bin<T&>>{});
}

template <class T, std::size_t Extent, class P>
    requires borrowable_as<P, T>
auto decode_bytes(P&& payload, type_tag<std::span<T, Extent>>)
    -> std::expected<std::span<T, Extent>, conversion_failure> {
    return borrow<T, Extent>(payload);
}

template <class T, class Tag, class P>
    requires borrowable_as<P, T>
auto decode_bytes(P&& payload, type_tag<flexarray_view<T, Tag>>)
    -> std::expected<flexarray_view<T, Tag>, conversion_failure> {
    return cast<flexarray_view<T, Tag>>(payload);
}

template <class T, class Tag, class Allocator, class P>
    requires borrowable_as<P, T> && requires(P& payload) {
        detail::flexarray::checked_cast<flexarray_ref<T, Tag, Allocator>>(payload);
    }
auto decode_bytes(P&& payload, type_tag<flexarray_ref<T, Tag, Allocator>>)
    -> std::expected<flexarray_ref<T, Tag, Allocator>, conversion_failure> {
    return cast<flexarray_ref<T, Tag, Allocator>>(payload);
}

template <class T, class Tag, class Allocator, byte_owner P>
auto decode_bytes(P&& payload, type_tag<bq::flexarray<T, Tag, Allocator>>)
    -> std::expected<bq::flexarray<T, Tag, Allocator>, conversion_failure> {
    return cast<bq::flexarray<T, Tag, Allocator>>(std::forward<P>(payload));
}

template <class T, byte_owner P>
    requires numeric_text<T>
auto decode_bytes(P&& payload, type_tag<T>) -> std::expected<T, conversion_failure> {
    return parse<T>(payload);
}

template <detail::character C, byte_owner P>
auto decode_bytes(P&& payload, type_tag<C>) -> std::expected<C, conversion_failure> {
    return decode_bytes(payload, type_tag<bin<C>>{});
}

template <class C, class Traits, class StringAllocator, byte_owner P>
    requires detail::character<C> && std::default_initializable<StringAllocator>
auto decode_bytes(P&& payload, type_tag<std::basic_string<C, Traits, StringAllocator>>)
    -> std::expected<std::basic_string<C, Traits, StringAllocator>, conversion_failure> {
    if (payload.size() % sizeof(C) != 0) {
        return size_failure;
    }
    std::basic_string<C, Traits, StringAllocator> text(payload.size() / sizeof(C), C{});
    if (!text.empty()) {
        std::memcpy(text.data(), payload.data(), payload.size());
    }
    return text;
}

template <class C, class Traits, class P>
    requires detail::character<C> && borrowable_as<P, C const>
auto decode_bytes(P&& payload, type_tag<std::basic_string_view<C, Traits>>)
    -> std::expected<std::basic_string_view<C, Traits>, conversion_failure> {
    return borrow<C const>(payload).transform([](std::span<C const> borrowed) {
        return std::basic_string_view<C, Traits>(borrowed.data(), borrowed.size());
    });
}

template <class PayloadTag, class Allocator, class C, class Traits>
    requires detail::character<C>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload,
                  std::basic_string_view<C, Traits> value)
    -> std::expected<void, conversion_failure> {
    payload.assign_range(std::as_bytes(std::span(value)));
    return {};
}

template <class PayloadTag, class Allocator, class C, class Traits, class StringAllocator>
    requires detail::character<C>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload,
                  std::basic_string<C, Traits, StringAllocator> const& value)
    -> std::expected<void, conversion_failure> {
    return encode_bytes(payload, std::basic_string_view<C, Traits>(value));
}

template <class PayloadTag, class Allocator, detail::flexarray::element T>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, bin<T> const& value)
    -> std::expected<void, conversion_failure> {
    payload.assign_range(std::as_bytes(std::span(std::addressof(value.value), 1)));
    return {};
}

template <class PayloadTag, class Allocator, class V>
    requires detail::character<std::remove_cvref_t<V>>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, V&& value)
    -> std::expected<void, conversion_failure> {
    return encode_bytes(payload, bin<std::remove_cvref_t<V>>{value});
}

template <class PayloadTag, class Allocator, detail::character_array V>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, V&& value)
    -> std::expected<void, conversion_failure> {
    return encode_bytes(payload, array_text(value));
}

template <class PayloadTag, class Allocator, detail::character_pointer V>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, V&& value)
    -> std::expected<void, conversion_failure> {
    return encode_bytes(payload, std::basic_string_view(value));
}

template <class PayloadTag, class Allocator, class V>
    requires numeric_text<std::remove_cvref_t<V>>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, V&& value)
    -> std::expected<void, conversion_failure> {
    format(payload, value);
    return {};
}

template <class PayloadTag, class Allocator, borrowed_handle V>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload, V&& value)
    -> std::expected<void, conversion_failure> {
    payload.assign_range(std::as_bytes(std::span(value.data(), value.size())));
    return {};
}

template <class PayloadTag, class Allocator, class T, class Tag, class SourceAllocator>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload,
                  bq::flexarray<T, Tag, SourceAllocator> const& value)
    -> std::expected<void, conversion_failure> {
    payload.assign_storage(value);
    return {};
}

template <class PayloadTag, class Allocator, class T, class Tag, class SourceAllocator>
auto encode_bytes(bq::flexarray<std::byte, PayloadTag, Allocator>& payload,
                  bq::flexarray<T, Tag, SourceAllocator>&& value)
    -> std::expected<void, conversion_failure> {
    payload.assign_storage(std::move(value));
    return {};
}

template <class Tree>
concept byte_tree = requires { typename std::remove_cvref_t<Tree>::payload_type; } &&
                    byte_owner<typename std::remove_cvref_t<Tree>::payload_type>;

} // namespace detail::flexarray_codec

template <detail::flexarray_codec::byte_tree Tree, class Request>
auto decode_tree(Tree&& source, type_tag<Request> request)
    -> decltype(detail::flexarray_codec::decode_bytes(std::forward<Tree>(source).payload(),
                                                      request)) {
    return detail::flexarray_codec::decode_bytes(std::forward<Tree>(source).payload(), request);
}

template <detail::flexarray_codec::byte_tree Tree, class Value>
    requires(!std::is_const_v<Tree>) && requires(Tree& target, Value&& value) {
        detail::flexarray_codec::encode_bytes(target.payload(), std::forward<Value>(value));
    }
auto encode_tree(Tree& target, Value&& value) -> std::expected<void, conversion_failure> {
    return detail::flexarray_codec::encode_bytes(target.payload(), std::forward<Value>(value));
}

} // namespace bq
