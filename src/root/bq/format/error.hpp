#pragma once

#include <cstddef>
#include <system_error>
#include <type_traits>

namespace bq::format {

enum class errc {
    syntax = 1,
    depth_limit,
    entry_limit,
    invalid_text,
    unsupported,
    invalid_value,
    sink_full
};

std::error_category const& category() noexcept;

inline std::error_condition make_error_condition(errc condition) noexcept {
    return {static_cast<int>(condition), category()};
}

struct error {
    std::error_code code;
    std::size_t offset;

    friend bool operator==(error const&, error const&) noexcept = default;
};

} // namespace bq::format

template <>
struct std::is_error_condition_enum<bq::format::errc> : std::true_type {};
