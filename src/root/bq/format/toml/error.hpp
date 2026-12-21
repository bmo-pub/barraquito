#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::toml {

enum class read_errc {
    syntax = 1,
    unexpected_end,
    depth_limit,
    entry_limit,
    invalid_text,
    redefinition
};

enum class write_errc { sink_full = 1, invalid_value, invalid_text, invalid_option };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::syntax:
        return {"syntax error", errc::syntax, "syntax"};
    case read_errc::unexpected_end:
        return {"unexpected end of input", errc::syntax, "unexpected_end"};
    case read_errc::depth_limit:
        return {"max_depth exceeded", errc::depth_limit, "depth_limit"};
    case read_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    case read_errc::invalid_text:
        return {"text is not valid UTF-8 or Unicode", errc::invalid_text, "invalid_text"};
    case read_errc::redefinition:
        return {"key or table defined twice", errc::syntax, "redefinition"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as TOML", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_text:
        return {"text is not valid UTF-8", errc::invalid_text, "invalid_text"};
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

} // namespace bq::format::toml
