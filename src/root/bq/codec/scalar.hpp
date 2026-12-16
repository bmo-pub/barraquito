#pragma once

#include <bq/detail/flexarray_codec.hpp>
#include <bq/detail/parse_number.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iterator>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace bq::detail::scalar_codec {

template <class T, class... Types>
concept one_of = (std::same_as<T, Types> || ...);

template <class T>
concept floating_text = one_of<T, float, double, long double> && requires(char* buffer, T value) {
    std::to_chars(buffer, buffer, value, std::chars_format::general);
};

template <floating_text T>
inline constexpr bool writes_shortest_text =
#if defined(__cpp_lib_to_chars)
    true;
#else
    !std::same_as<T, long double> ||
    std::numeric_limits<long double>::digits == std::numeric_limits<double>::digits;
#endif

template <class T>
concept numeric_text =
    one_of<T, signed char, unsigned char, short, unsigned short, int, unsigned int, long,
           unsigned long, long long, unsigned long long, bool> ||
    floating_text<T>;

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

template <class T>
inline constexpr bool parses_nonfinite_text =
#if defined(__GLIBCXX__)
    std::same_as<T, long double> ||
#endif
    (floating_text<T> && !has_std_from_chars<T>);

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

template <numeric_text T, flexarray_codec::byte_payload Payload>
std::expected<T, conversion_failure> parse(Payload const& payload) {
    auto const text =
        std::string_view(reinterpret_cast<char const*>(payload.data()), payload.size());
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
        auto const error = parse_number(text, value);
        if (error == std::errc::result_out_of_range) {
            return out_of_range;
        }
        if (error != std::errc{}) {
            return invalid_text;
        }
        return value;
    }
}

inline constexpr std::size_t all_digits_text_capacity =
    std::numeric_limits<long double>::max_digits10 + std::string_view("-.e+99999").size();

template <std::size_t Size>
char* write_all_digits(char (&text)[Size], long double value) {
    static_assert(Size >= all_digits_text_capacity);
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream.precision(std::numeric_limits<long double>::max_digits10);
    stream << value;
    auto const written = std::move(stream).str();
    return std::ranges::copy(written, text).out;
}

template <numeric_text T, class Tag, class Allocator>
void format(bq::flexarray<std::byte, Tag, Allocator>& payload, T value) {
    if constexpr (std::same_as<T, bool>) {
        auto const text = std::string_view(value ? "true" : "false");
        payload.assign_range(std::as_bytes(std::span(text)));
    } else {
        char text[64];
        auto const end = [&] {
            if constexpr (!floating_text<T>) {
                return std::to_chars(std::begin(text), std::end(text), value).ptr;
            } else if constexpr (writes_shortest_text<T>) {
                return std::to_chars(std::begin(text), std::end(text), value,
                                     std::chars_format::general)
                    .ptr;
            } else {
                return write_all_digits(text, value);
            }
        }();
        payload.assign_range(std::as_bytes(std::span(text, end)));
    }
}

} // namespace bq::detail::scalar_codec

namespace bq {

template <detail::flexarray_codec::byte_source_tree Tree, detail::scalar_codec::numeric_text T>
auto decode_tree(Tree&& source, type_tag<T>) -> std::expected<T, conversion_failure> {
    return detail::scalar_codec::parse<T>(source.payload());
}

template <detail::flexarray_codec::byte_tree Tree, class V>
    requires detail::scalar_codec::numeric_text<std::remove_cvref_t<V>>
auto encode_tree(Tree& target, V&& value) -> std::expected<void, conversion_failure> {
    detail::scalar_codec::format(target.payload(), value);
    return {};
}

} // namespace bq
