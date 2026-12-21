#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::csv {

enum class read_errc { unexpected_end = 1, unsupported_encoding, entry_limit, invalid_option };

enum class write_errc { sink_full = 1, invalid_value, invalid_option };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::unexpected_end:
        return {"input ends inside a quoted field", errc::syntax, "unexpected_end"};
    case read_errc::unsupported_encoding:
        return {"input is UTF-16 or UTF-32", errc::unsupported, "unsupported_encoding"};
    case read_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    case read_errc::invalid_option:
        return {"invalid option value", errc::invalid_value, "invalid_option"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as CSV", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_option:
        return {"invalid option value", errc::invalid_value, "invalid_option"};
    }
    return {};
}

BQ_PUBLIC_API std::error_category const& category(read_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(write_errc) noexcept;

using bq::format::make_error_code;

using read_error = bq::format::text_read_error;
using write_error = bq::format::write_error;

} // namespace bq::format::csv
