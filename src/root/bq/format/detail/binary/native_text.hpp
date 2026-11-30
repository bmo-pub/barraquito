#pragma once

#include <bq/base_encoding.hpp>
#include <bq/format/detail/markers.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace bq::format::detail::binary {

// ADR 0018: a Payload up to 4 KiB that passes the text check is a text string.
inline constexpr std::size_t max_text_payload_size = 4096;

// ADR 0012: `$b64:` + the standard base64 of the Key bytes, for Formats without byte-string keys.
inline std::string_view binary_key_text(std::string_view key, std::string& buffer) {
    constexpr auto prefix = markers::binary_key;
    buffer.assign(prefix);
    buffer.resize(prefix.size() + base_encoded_size<base64>(key.size()));
    (void)base_encode<base64>(std::as_bytes(std::span(key)),
                              std::span(buffer).subspan(prefix.size()));
    return buffer;
}

} // namespace bq::format::detail::binary
