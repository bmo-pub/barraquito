#pragma once

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

inline std::string_view text_of(std::ranges::contiguous_range auto const& data) {
    return {reinterpret_cast<char const*>(std::ranges::data(data)), std::ranges::size(data)};
}

namespace detail {

template <class Number>
std::optional<Number> parse_whole(std::string_view text) {
    Number value{};
    auto const [end, errc] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (errc != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

} // namespace detail

// Two Payloads that are equal, or that parse to the same integer or the same double.
inline bool same_number_or_text(std::string_view left, std::string_view right) {
    if (left == right) {
        return true;
    }
    auto const left_integer = detail::parse_whole<std::int64_t>(left);
    auto const right_integer = detail::parse_whole<std::int64_t>(right);
    if (left_integer && right_integer) {
        return *left_integer == *right_integer;
    }
    auto const left_double = detail::parse_whole<double>(left);
    auto const right_double = detail::parse_whole<double>(right);
    return left_double && right_double && *left_double == *right_double;
}

// Tree equality with `same_number_or_text` for Payloads. Entries with the same Key keep their
// order; the order of distinct Keys is free, as in a JSON object.
template <class Tree>
bool equal_up_to_numbers(Tree const& left, Tree const& right) {
    if (!same_number_or_text(text_of(left.payload()), text_of(right.payload())) ||
        left.children().size() != right.children().size()) {
        return false;
    }
    auto const by_key = [](Tree const& tree) {
        std::vector<std::pair<std::string_view, Tree const*>> children;
        children.reserve(tree.children().size());
        for (auto const& [key, child] : tree.children()) {
            children.emplace_back(key, &child);
        }
        std::ranges::stable_sort(children, {}, &std::pair<std::string_view, Tree const*>::first);
        return children;
    };
    auto const left_children = by_key(left);
    auto const right_children = by_key(right);
    for (std::size_t at = 0; at < left_children.size(); ++at) {
        if (left_children[at].first != right_children[at].first ||
            !equal_up_to_numbers(*left_children[at].second, *right_children[at].second)) {
            return false;
        }
    }
    return true;
}

} // namespace bq::test::binary
