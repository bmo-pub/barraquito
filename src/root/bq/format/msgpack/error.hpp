#pragma once

#include <bq/format/error.hpp>

#include <system_error>
#include <type_traits>

namespace bq::msgpack {

enum class read_errc {
    syntax = 1,
    unexpected_end,
    trailing_data,
    depth_limit,
    entry_limit,
    unsupported_key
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
    friend bool operator==(read_error const&, read_error const&) noexcept = default;
};

struct write_error : bq::format::error {
    void const* tree = nullptr;

    friend bool operator==(write_error const&, write_error const&) noexcept = default;
};

} // namespace bq::msgpack

template <>
struct std::is_error_code_enum<bq::msgpack::read_errc> : std::true_type {};

template <>
struct std::is_error_code_enum<bq::msgpack::write_errc> : std::true_type {};
