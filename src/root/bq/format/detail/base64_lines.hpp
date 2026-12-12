#pragma once

#include <cstddef>

namespace bq::format::detail {

// Base64 lines hold whole 4-character groups; `0` = one line.
constexpr bool is_base64_line_width(std::size_t width) noexcept {
    return width % 4 == 0;
}

} // namespace bq::format::detail
