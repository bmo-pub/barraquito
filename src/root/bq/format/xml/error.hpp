#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::xml {

enum class read_errc {
    syntax = 1,
    unexpected_end,
    depth_limit,
    entry_limit,
    invalid_text,
    unsupported_encoding,
    unsupported_entity,
    entity_limit
};

enum class write_errc { sink_full = 1, invalid_value, invalid_text, invalid_option };

constexpr error_info describe(read_errc code) noexcept {
    switch (code) {
    case read_errc::syntax:
        return {"input is not well-formed XML", errc::syntax, "syntax"};
    case read_errc::unexpected_end:
        return {"input ends before the document is complete", errc::syntax, "unexpected_end"};
    case read_errc::depth_limit:
        return {"max_depth exceeded", errc::depth_limit, "depth_limit"};
    case read_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    case read_errc::invalid_text:
        return {"input is not well-formed UTF-8", errc::invalid_text, "invalid_text"};
    case read_errc::unsupported_encoding:
        return {"input encoding is not supported", errc::unsupported, "unsupported_encoding"};
    case read_errc::unsupported_entity:
        return {"external or skipped entity reference", errc::unsupported, "unsupported_entity"};
    case read_errc::entity_limit:
        return {"entity expansion exceeds the amplification limit", {}, "entity_limit"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as XML", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_text:
        return {"text is not well-formed UTF-8", errc::invalid_text, "invalid_text"};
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

} // namespace bq::format::xml
