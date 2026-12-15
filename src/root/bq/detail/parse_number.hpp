#pragma once

#include <boost/charconv/detail/fast_float/fast_float.hpp>

#include <charconv>
#include <cmath>
#include <concepts>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace bq::detail {

template <class Number>
concept has_std_from_chars =
    requires(char const* first, Number& value) { std::from_chars(first, first, value); };

template <class Number>
concept has_fast_float_from_chars = std::same_as<Number, float> || std::same_as<Number, double>;

template <class Result>
std::errc fully_consumed(std::string_view text, Result const& result) {
    if (result.ec != std::errc{}) {
        return result.ec;
    }
    return result.ptr == text.data() + text.size() ? std::errc{} : std::errc::invalid_argument;
}

inline bool is_general_decimal_text(std::string_view text) noexcept {
    auto const is_digit = [](char c) { return c >= '0' && c <= '9'; };
    auto position = text.begin();
    auto const skip_digits = [&] {
        auto const start = position;
        while (position != text.end() && is_digit(*position)) {
            ++position;
        }
        return position - start;
    };
    if (position != text.end() && *position == '-') {
        ++position;
    }
    auto mantissa_digits = skip_digits();
    if (position != text.end() && *position == '.') {
        ++position;
        mantissa_digits += skip_digits();
    }
    if (mantissa_digits == 0) {
        return false;
    }
    if (position != text.end() && (*position == 'e' || *position == 'E')) {
        ++position;
        if (position != text.end() && (*position == '+' || *position == '-')) {
            ++position;
        }
        if (skip_digits() == 0) {
            return false;
        }
    }
    return position == text.end();
}

template <class Number>
std::errc parse_number(std::string_view text, Number& value) {
    auto const first = text.data();
    auto const last = text.data() + text.size();
    if constexpr (has_std_from_chars<Number>) {
        return fully_consumed(text, std::from_chars(first, last, value));
    } else if constexpr (has_fast_float_from_chars<Number>) {
        return fully_consumed(text,
                              boost::charconv::detail::fast_float::from_chars(first, last, value));
    } else {
        if (!is_general_decimal_text(text)) {
            return std::errc::invalid_argument;
        }
        std::istringstream stream{std::string(text)};
        stream.imbue(std::locale::classic());
        stream >> value;
        if (stream.fail()) {
            // strtold reports ERANGE also for a subnormal that it reads exactly. After the syntax
            // check, a zero result can only be an underflow.
            if (value == 0 || std::isinf(value)) {
                return std::errc::result_out_of_range;
            }
        }
        return stream.peek() == std::char_traits<char>::eof() ? std::errc{}
                                                              : std::errc::invalid_argument;
    }
}

} // namespace bq::detail
