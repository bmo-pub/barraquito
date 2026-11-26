#pragma once

#include <bq/format/error.hpp>

#include <cstddef>
#include <system_error>
#include <type_traits>

namespace bq::yaml {

enum class read_errc {
    syntax = 1,
    unexpected_end,
    depth_limit,
    entry_limit,
    multiple_documents,
    unsupported_key,
    unsupported_encoding,
    unknown_anchor,
    recursive_alias,
    invalid_merge
};

enum class write_errc { sink_full = 1, invalid_value };

std::error_category const& read_category() noexcept;
std::error_category const& write_category() noexcept;

inline std::error_code make_error_code(read_errc code) noexcept {
    return {static_cast<int>(code), read_category()};
}

inline std::error_code make_error_code(write_errc code) noexcept {
    return {static_cast<int>(code), write_category()};
}

struct read_error : bq::format::error {
    std::size_t line;
    std::size_t column;

    friend bool operator==(read_error const&, read_error const&) noexcept = default;
};

struct write_error : bq::format::error {
    void const* tree = nullptr;

    friend bool operator==(write_error const&, write_error const&) noexcept = default;
};

} // namespace bq::yaml

template <>
struct std::is_error_code_enum<bq::yaml::read_errc> : std::true_type {};

template <>
struct std::is_error_code_enum<bq::yaml::write_errc> : std::true_type {};
