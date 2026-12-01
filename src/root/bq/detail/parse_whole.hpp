#pragma once

#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace bq::detail {

// True when `std::from_chars` reads all of `text` into `value` without error.
// libc++ 19 has no floating-point std::from_chars, so floating types fall back to a stream in the
// classic locale. That stream sets failbit when strtod reports ERANGE, also for a subnormal it
// reads exactly; a nonzero finite result is a subnormal, which std::from_chars accepts.
template <class Number>
bool parse_whole(std::string_view text, Number& value) {
    if constexpr (requires(char const* first) { std::from_chars(first, first, value); }) {
        auto const [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        return error == std::errc() && end == text.data() + text.size();
    } else {
        if (text.empty() || text.front() == '+' ||
            text.find_first_not_of("0123456789+-.eE") != std::string_view::npos) {
            return false;
        }
        std::istringstream stream{std::string(text)};
        stream.imbue(std::locale::classic());
        stream >> value;
        bool const read = !stream.fail() || (value != 0 && std::isfinite(value));
        return read && stream.peek() == std::char_traits<char>::eof();
    }
}

} // namespace bq::detail
