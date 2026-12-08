#pragma once

#include <bq/format.hpp>
#include <bq/make_tree.hpp>

#include <optional>
#include <string_view>
#include <vector>

namespace bq::test {

struct built_format {
    bq::format::mux::base const& format;
    bq::doc document;
};

[[maybe_unused]] inline bq::doc section_document() {
    return bq::make_doc({{"a", {{"b", "cd"}, {"e", "fgh"}}}});
}

[[maybe_unused]] inline bq::doc row_document() {
    using namespace std::string_view_literals;
    return bq::make_doc({{bq::append(""sv), {{"a", "1"}, {"b", "2"}}},
                         {bq::append(""sv), {{"a", "3"}, {"b", "4"}}}});
}

// Each built Format with a Document that it can round-trip.
inline std::vector<built_format> built_formats() {
    std::vector<built_format> formats;
#if BQ_FORMAT_BQD
    formats.push_back({bq::format::bqd::mux_base(), section_document()});
#endif
#if BQ_FORMAT_BQZ
    formats.push_back({bq::format::bqz::mux_base(), section_document()});
#endif
#if BQ_FORMAT_JSON
    formats.push_back({bq::format::json::mux_base(), section_document()});
#endif
#if BQ_FORMAT_YAML
    formats.push_back({bq::format::yaml::mux_base(), section_document()});
#endif
#if BQ_FORMAT_TOML
    formats.push_back({bq::format::toml::mux_base(), section_document()});
#endif
#if BQ_FORMAT_UE_INI
    formats.push_back({bq::format::ue_ini::mux_base(), section_document()});
#endif
#if BQ_FORMAT_XML
    formats.push_back({bq::format::xml::mux_base(), section_document()});
#endif
#if BQ_FORMAT_CBOR
    formats.push_back({bq::format::cbor::mux_base(), section_document()});
#endif
#if BQ_FORMAT_MSGPACK
    formats.push_back({bq::format::msgpack::mux_base(), section_document()});
#endif
#if BQ_FORMAT_BSON
    formats.push_back({bq::format::bson::mux_base(), section_document()});
#endif
#if BQ_FORMAT_UBJSON
    formats.push_back({bq::format::ubjson::mux_base(), section_document()});
#endif
#if BQ_FORMAT_CSV
    formats.push_back({bq::format::csv::mux_base(), row_document()});
#endif
    return formats;
}

// The error of the `bq::format::exception` that `call` throws; empty if it throws none.
template <class Call>
std::optional<bq::format::mux::error> mux_failure(Call&& call) {
    try {
        call();
    } catch (bq::format::exception const& failure) {
        return failure.error();
    }
    return std::nullopt;
}

} // namespace bq::test
