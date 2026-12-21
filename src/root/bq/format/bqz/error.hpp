#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/bqd/error.hpp>
#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::bqz {

// The first five codes have the values of `bqd::read_errc`.
enum class read_errc {
    syntax = 1,
    unexpected_end,
    trailing_data,
    depth_limit,
    entry_limit,
    truncated_frame,
    bad_frame,
    bad_block,
    checksum_mismatch,
    size_mismatch,
    unsupported_frame,
    size_limit
};

namespace detail {
constexpr bool same_value(read_errc code, bqd::read_errc raw) noexcept {
    return static_cast<int>(code) == static_cast<int>(raw);
}
} // namespace detail

static_assert(detail::same_value(read_errc::syntax, bqd::read_errc::syntax));
static_assert(detail::same_value(read_errc::unexpected_end, bqd::read_errc::unexpected_end));
static_assert(detail::same_value(read_errc::trailing_data, bqd::read_errc::trailing_data));
static_assert(detail::same_value(read_errc::depth_limit, bqd::read_errc::depth_limit));
static_assert(detail::same_value(read_errc::entry_limit, bqd::read_errc::entry_limit));

enum class write_errc { sink_full = 1, invalid_value, invalid_option };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::syntax:
    case read_errc::unexpected_end:
    case read_errc::trailing_data:
    case read_errc::depth_limit:
    case read_errc::entry_limit:
        return bqd::describe(static_cast<bqd::read_errc>(code));
    case read_errc::truncated_frame:
        return {"truncated LZ4 frame", errc::syntax, "truncated_frame"};
    case read_errc::bad_frame:
        return {"bad LZ4 frame", errc::syntax, "bad_frame"};
    case read_errc::bad_block:
        return {"bad LZ4 block", errc::syntax, "bad_block"};
    case read_errc::checksum_mismatch:
        return {"LZ4 checksum mismatch", errc::syntax, "checksum_mismatch"};
    case read_errc::size_mismatch:
        return {"LZ4 content size mismatch", errc::syntax, "size_mismatch"};
    case read_errc::unsupported_frame:
        return {"unsupported LZ4 frame", errc::unsupported, "unsupported_frame"};
    case read_errc::size_limit:
        return {"max_size exceeded", errc::size_limit, "size_limit"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as bqz", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_option:
        return {"invalid option value", errc::invalid_value, "invalid_option"};
    }
    return {};
}

BQ_PUBLIC_API std::error_category const& category(read_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(write_errc) noexcept;

using bq::format::make_error_code;

using read_error = bq::format::error;
using write_error = bq::format::write_error;

} // namespace bq::format::bqz
