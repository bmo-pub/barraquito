#pragma once

#include <bq/detail/config.hpp>

#include <bq/format/error.hpp>

#include <system_error>

namespace bq::format::yaml {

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

enum class write_errc { sink_full = 1, invalid_value, invalid_option };

enum class dereference_errc {
    unknown_anchor = 1,
    recursive_alias,
    unsupported_key,
    invalid_merge,
    depth_limit,
    entry_limit
};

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
    case read_errc::multiple_documents:
        return {"more than one document", errc::unsupported, "multiple_documents"};
    case read_errc::unsupported_key:
        return {"key is not a scalar", errc::unsupported, "unsupported_key"};
    case read_errc::unsupported_encoding:
        return {"input is not UTF-8", errc::unsupported, "unsupported_encoding"};
    case read_errc::unknown_anchor:
        return {"alias to an unknown anchor", errc::syntax, "unknown_anchor"};
    case read_errc::recursive_alias:
        return {"alias inside its own anchor", errc::syntax, "recursive_alias"};
    case read_errc::invalid_merge:
        return {"merge key in a mapping with a marker", errc::syntax, "invalid_merge"};
    }
    return {};
}

constexpr error_info describe(write_errc code) noexcept {
    switch (code) {
    case write_errc::sink_full:
        return {"output is full", errc::sink_full, "sink_full"};
    case write_errc::invalid_value:
        return {"value cannot be written as YAML", errc::invalid_value, "invalid_value"};
    case write_errc::invalid_option:
        return {"invalid option value", errc::invalid_value, "invalid_option"};
    }
    return {};
}

constexpr error_info describe(dereference_errc code) noexcept {
    switch (code) {
    case dereference_errc::unknown_anchor:
        return {"alias to an unknown anchor", errc::invalid_value, "unknown_anchor"};
    case dereference_errc::recursive_alias:
        return {"alias inside its own anchor", errc::invalid_value, "recursive_alias"};
    case dereference_errc::unsupported_key:
        return {"merged key is not a scalar", errc::unsupported, "unsupported_key"};
    case dereference_errc::invalid_merge:
        return {"invalid merge value", errc::invalid_value, "invalid_merge"};
    case dereference_errc::depth_limit:
        return {"max_depth exceeded", errc::depth_limit, "depth_limit"};
    case dereference_errc::entry_limit:
        return {"max_entries exceeded", errc::entry_limit, "entry_limit"};
    }
    return {};
}

BQ_PUBLIC_API std::error_category const& category(read_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(write_errc) noexcept;
BQ_PUBLIC_API std::error_category const& category(dereference_errc) noexcept;

using bq::format::make_error_code;

using read_error = bq::format::text_read_error;
using write_error = bq::format::write_error;

} // namespace bq::format::yaml
