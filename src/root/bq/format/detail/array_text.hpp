#pragma once

#include <cstddef>
#include <string_view>

namespace bq::detail::format {

// A `char[N]` loses only a last '\0', so a string literal reads as written (ADR 0032).
template <std::size_t N>
constexpr std::string_view array_text(char const (&input)[N]) noexcept {
    std::string_view text(input, N);
    if (text.ends_with('\0')) {
        text.remove_suffix(1);
    }
    return text;
}

} // namespace bq::detail::format
