#pragma once

#include <cstddef>
#include <string_view>

namespace bq::detail::object_format::interop_names {

inline constexpr std::string_view prefix = "$t:";
inline constexpr std::string_view array = "$t:arr";
inline constexpr std::string_view object = "$t:obj";
inline constexpr std::string_view null = "$t:null";
inline constexpr std::string_view number = "$t:num";
inline constexpr std::string_view boolean = "$t:bool";
inline constexpr std::string_view string = "$t:str";

// The n of a text of the form $ⁿt:…, or 0 for any other text.
constexpr std::size_t reserved_dollars(std::string_view text) noexcept {
    auto const dollars = text.find_first_not_of('$');
    if (dollars == 0 || dollars == std::string_view::npos ||
        !text.substr(dollars).starts_with(prefix.substr(1))) {
        return 0;
    }
    return dollars;
}

} // namespace bq::detail::object_format::interop_names
