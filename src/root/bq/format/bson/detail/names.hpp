#pragma once

#include <bq/format/bson/detail/parser.hpp>
#include <bq/format/detail/binary/number.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// ADR 0024, 0030, 0039: BSON Interop names and Payload rules.
namespace bq::format::bson::detail {

namespace names {
inline constexpr std::string_view double_value = "double";
inline constexpr std::string_view string = "string";
inline constexpr std::string_view binary = "binData";
inline constexpr std::string_view undefined = "undefined";
inline constexpr std::string_view object_id = "objectId";
inline constexpr std::string_view boolean = "bool";
inline constexpr std::string_view date = "date";
inline constexpr std::string_view null = "null";
inline constexpr std::string_view db_pointer = "dbPointer";
inline constexpr std::string_view javascript = "javascript";
inline constexpr std::string_view symbol = "symbol";
inline constexpr std::string_view javascript_with_scope = "javascriptWithScope";
inline constexpr std::string_view int32 = "int";
inline constexpr std::string_view int64 = "long";
inline constexpr std::string_view decimal = "decimal";
inline constexpr std::string_view min_key = "minKey";
inline constexpr std::string_view max_key = "maxKey";
} // namespace names

// Container Descriptor qualifiers and the fixed Children of the structural types.
namespace structural {
inline constexpr std::string_view timestamp = "timestamp";
inline constexpr std::string_view time = "time";
inline constexpr std::string_view increment = "increment";
inline constexpr std::string_view regex = "regex";
inline constexpr std::string_view pattern = "pattern";
inline constexpr std::string_view options = "options";
} // namespace structural

struct named_type {
    std::string_view name;
    element_type type;
};

// Every type with a `$bq:t` name; strings are untyped on read.
inline constexpr std::array<named_type, 17> named_types = {{
    {names::double_value, element_type::double_value},
    {names::string, element_type::string},
    {names::binary, element_type::binary},
    {names::undefined, element_type::undefined},
    {names::object_id, element_type::object_id},
    {names::boolean, element_type::boolean},
    {names::date, element_type::utc_datetime},
    {names::null, element_type::null},
    {names::db_pointer, element_type::db_pointer},
    {names::javascript, element_type::javascript},
    {names::symbol, element_type::symbol},
    {names::javascript_with_scope, element_type::javascript_with_scope},
    {names::int32, element_type::int32},
    {names::int64, element_type::int64},
    {names::decimal, element_type::decimal128},
    {names::min_key, element_type::min_key},
    {names::max_key, element_type::max_key},
}};

constexpr std::string_view type_name(element_type type) noexcept {
    for (auto const& entry : named_types) {
        if (entry.type == type) {
            return entry.name;
        }
    }
    return {};
}

constexpr std::optional<element_type> type_of_name(std::string_view name) noexcept {
    for (auto const& entry : named_types) {
        if (entry.name == name) {
            return entry.type;
        }
    }
    return std::nullopt;
}

struct text_buffers {
    format::detail::binary::integer_text_buffer integer;
    format::detail::binary::float_text_buffer floating;
    std::string hex;
};

inline std::string_view unsigned_text(std::string_view bytes,
                                      format::detail::binary::integer_text_buffer& buffer) {
    return format::detail::binary::integer_text({false, little_endian_value(bytes)}, buffer);
}

// Timestamp: `increment` in the low and `time` in the high 32 bits.
struct timestamp_text {
    format::detail::binary::integer_text_buffer time_buffer;
    format::detail::binary::integer_text_buffer increment_buffer;
    std::string_view time;
    std::string_view increment;

    explicit timestamp_text(std::string_view bytes)
        : time(unsigned_text(bytes.substr(4), time_buffer)),
          increment(unsigned_text(bytes.substr(0, 4), increment_buffer)) {}

    timestamp_text(timestamp_text const&) = delete;
    timestamp_text& operator=(timestamp_text const&) = delete;
};

// ADR 0039: ObjectId and decimal128 as lowercase hex digits in wire order.
inline std::string_view hex_text(std::string_view bytes, std::string& buffer) {
    constexpr std::string_view digits = "0123456789abcdef";
    buffer.clear();
    for (auto const byte : bytes) {
        buffer.push_back(digits[static_cast<std::uint8_t>(byte) >> 4]);
        buffer.push_back(digits[static_cast<std::uint8_t>(byte) & 0xF]);
    }
    return buffer;
}

// Spec "Interop Profile: Scalars": the Payload text of a fixed-size scalar other than timestamp.
inline std::string_view scalar_text(element_type type, std::string_view bytes,
                                    text_buffers& buffers) {
    using format::detail::binary::integer_text;
    using format::detail::binary::signed_integer;
    switch (type) {
    case element_type::double_value:
        return format::detail::binary::float_text(little_endian_value(bytes), 8, buffers.floating);
    case element_type::boolean:
        return bytes[0] ? "true" : "false";
    case element_type::int32:
        return integer_text(signed_integer::of(static_cast<std::int32_t>(
                                static_cast<std::uint32_t>(little_endian_value(bytes)))),
                            buffers.integer);
    case element_type::object_id:
    case element_type::decimal128:
        return hex_text(bytes, buffers.hex);
    default: // int64, UTC datetime
        return integer_text(
            signed_integer::of(static_cast<std::int64_t>(little_endian_value(bytes))),
            buffers.integer);
    }
}

constexpr int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// Exactly `2 * size` hex digits of either case, as bytes in text order.
inline bool parse_hex(std::string_view text, std::size_t size, std::string& bytes) {
    if (text.size() != 2 * size) {
        return false;
    }
    bytes.clear();
    for (std::size_t at = 0; at < text.size(); at += 2) {
        auto const high = hex_digit(text[at]);
        auto const low = hex_digit(text[at + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        bytes.push_back(static_cast<char>(high << 4 | low));
    }
    return true;
}

inline std::string_view little_endian_bytes(std::uint64_t value, std::size_t size,
                                            std::string& bytes) {
    bytes.clear();
    append_little_endian(bytes, size, value);
    return bytes;
}

// Spec "Interop Profile: Writing: Values": the value bytes of a fixed-size or empty scalar
// Payload, or nullopt when the Payload is not valid for the type.
inline std::optional<std::string_view> scalar_bytes(element_type type, std::string_view text,
                                                    std::string& bytes) {
    switch (type) {
    case element_type::double_value: {
        auto const bits = format::detail::binary::float_bits(text, 8);
        if (!bits) {
            return std::nullopt;
        }
        return little_endian_bytes(*bits, 8, bytes);
    }
    case element_type::int32: {
        std::int32_t value;
        if (!format::detail::binary::parse_decimal(text, value)) {
            return std::nullopt;
        }
        return little_endian_bytes(static_cast<std::uint32_t>(value), 4, bytes);
    }
    case element_type::int64:
    case element_type::utc_datetime: {
        std::int64_t value;
        if (!format::detail::binary::parse_decimal(text, value)) {
            return std::nullopt;
        }
        return little_endian_bytes(static_cast<std::uint64_t>(value), 8, bytes);
    }
    case element_type::boolean:
        if (text != "true" && text != "false") {
            return std::nullopt;
        }
        return little_endian_bytes(text == "true", 1, bytes);
    case element_type::object_id:
        return parse_hex(text, object_id_size, bytes) ? std::optional(std::string_view(bytes))
                                                      : std::nullopt;
    case element_type::decimal128:
        return parse_hex(text, decimal128_size, bytes) ? std::optional(std::string_view(bytes))
                                                       : std::nullopt;
    case element_type::null:
    case element_type::undefined:
    case element_type::min_key:
    case element_type::max_key:
        return text.empty() ? std::optional(std::string_view()) : std::nullopt;
    default:
        return std::nullopt;
    }
}

// Spec "Interop Profile: Writing: Deprecated raw types": the inner sizes of a DBPointer (string,
// ObjectId) or code with scope (total size, string, document) match the Payload size, and each
// string and document ends with `0x00`.
inline bool raw_value_fits(element_type type, std::string_view value) noexcept {
    auto const int32_at = [&](std::size_t at) { return little_endian_value(value.substr(at, 4)); };
    // A string (int32 size, bytes, 0x00) at `at`, or 0 when it does not fit in `limit`.
    auto const string_end = [&](std::size_t at, std::size_t limit) -> std::size_t {
        if (limit < at + 4) {
            return 0;
        }
        auto const size = int32_at(at);
        if (size < 1 || size > limit - at - 4 || value[at + 4 + size - 1] != '\0') {
            return 0;
        }
        return at + 4 + static_cast<std::size_t>(size);
    };
    if (type == element_type::db_pointer) {
        auto const end = string_end(0, value.size());
        return end != 0 && value.size() - end == object_id_size;
    }
    constexpr std::size_t smallest_document = 5;
    if (value.size() < 4 || int32_at(0) != value.size()) {
        return false;
    }
    auto const scope = string_end(4, value.size());
    return scope != 0 && value.size() - scope >= smallest_document &&
           int32_at(scope) == value.size() - scope && value.back() == '\0';
}

// ADR 0024: at most one `$bq:x`, a subtype 0 … 255, only on `binData`.
inline std::optional<std::uint8_t> binary_subtype(std::string_view text) noexcept {
    std::uint8_t subtype;
    return format::detail::binary::parse_decimal(text, subtype) ? std::optional(subtype)
                                                                : std::nullopt;
}

} // namespace bq::format::bson::detail
