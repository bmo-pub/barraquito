#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::msgpack {

enum class read_errc {
    syntax = 1,
    unexpected_end,
    trailing_data,
    depth_limit,
    entry_limit,
    unsupported_key
};

enum class write_errc { sink_full = 1, invalid_value };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::syntax:
        return {"syntax error", errc::syntax, "syntax"};
    case read_errc::unexpected_end:
        return {"unexpected end of input", errc::syntax, "unexpected_end"};
    case read_errc::trailing_data:
        return {"data after the item", errc::syntax, "trailing_data"};
    case read_errc::depth_limit:
        return {"max_depth exceeded", errc::depth_limit, "depth_limit"};
    case read_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    case read_errc::unsupported_key:
        return {"array or map as a map key", errc::unsupported, "unsupported_key"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as MessagePack", errc::invalid_value, "invalid_value"};
    }
    return {};
}

BQ_PUBLIC_API std::error_category const& category(read_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(write_errc) noexcept;

using bq::format::make_error_code;

using read_error = bq::format::error;
using write_error = bq::format::write_error;

} // namespace bq::format::msgpack
