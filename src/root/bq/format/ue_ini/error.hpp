#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::ue_ini {

enum class read_errc { entry_limit = 1 };

enum class write_errc { sink_full = 1, invalid_value, invalid_text };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as Unreal INI", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_text:
        return {"text is not valid UTF-8", errc::invalid_text, "invalid_text"};
    }
    return {};
}

BQ_PUBLIC_API std::error_category const& category(read_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(write_errc) noexcept;

using bq::format::make_error_code;

using read_error = bq::format::text_read_error;
using write_error = bq::format::write_error;

} // namespace bq::format::ue_ini
