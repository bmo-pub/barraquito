#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace bq::test::binary {

// "a1 61 61" -> the bytes A1 61 61.
inline std::string bytes(std::string_view hex) {
    auto const digit = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    std::string out;
    for (std::size_t at = 0; at < hex.size();) {
        if (hex[at] == ' ') {
            ++at;
            continue;
        }
        out.push_back(static_cast<char>(digit(hex[at]) << 4 | digit(hex[at + 1])));
        at += 2;
    }
    return out;
}

inline std::string hex(std::span<std::byte const> data) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string out;
    for (auto const byte : data) {
        if (!out.empty()) {
            out.push_back(' ');
        }
        out.push_back(digits[std::to_integer<unsigned>(byte) >> 4]);
        out.push_back(digits[std::to_integer<unsigned>(byte) & 0xF]);
    }
    return out;
}

} // namespace bq::test::binary
