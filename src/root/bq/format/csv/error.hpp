#pragma once

#include <bq/format/error.hpp>

#include <cstddef>
#include <system_error>
#include <type_traits>

namespace bq::csv {

enum class read_errc { unexpected_end = 1, unsupported_encoding, entry_limit };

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

} // namespace bq::csv

template <>
struct std::is_error_code_enum<bq::csv::read_errc> : std::true_type {};

template <>
struct std::is_error_code_enum<bq::csv::write_errc> : std::true_type {};
