#pragma once

#include <string_view>

// ADR 0041, 0042, 0043.
namespace bq::format::xml::detail::names {

inline constexpr std::string_view attributes = "@";
inline constexpr std::string_view text = "#";
inline constexpr std::string_view comment = "!--";
inline constexpr std::string_view doctype = "!DOCTYPE";
inline constexpr std::string_view declaration = "?xml";
inline constexpr char processing_instruction_prefix = '?';

inline constexpr std::string_view marker_prefix = "bq:";
inline constexpr std::string_view marker_namespace = "urn:barraquito";
inline constexpr std::string_view marker_declaration = "xmlns:bq";
inline constexpr std::string_view root = "bq:root";
inline constexpr std::string_view payload = "bq:payload";
inline constexpr std::string_view key = "bq:key";
inline constexpr std::string_view key_name = "bq:name";
inline constexpr std::string_view key_name64 = "bq:name64";
inline constexpr std::string_view encoding = "bq:enc";
inline constexpr std::string_view base64_encoding = "b64";

} // namespace bq::format::xml::detail::names
