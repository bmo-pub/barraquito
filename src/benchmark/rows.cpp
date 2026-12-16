#include "rows.hpp"

#include "libraries.hpp"

#include <algorithm>
#include <iterator>
#include <string>

namespace bq::benchmark {

std::span<measured_format const> measured_formats() {
    // Keep in sync with the `#if` blocks of bq_rows.cpp, and with SConstruct: `bqz_rows.cpp` builds
    // only with bqz, `lz4_rows.cpp` only with bqz (the only user of the lz4 dependency).
    static std::vector<measured_format> const list{
        bqd_format(),
#if BQ_FORMAT_BQZ
        bqz_format(),
#endif
#if BQ_FORMAT_MSGPACK
        msgpack_format(),
#endif
#if BQ_FORMAT_CBOR
        cbor_format(),
#endif
#if BQ_FORMAT_BSON
        bson_format(),
#endif
#if BQ_FORMAT_JSON
        json_format(),
#endif
#if BQ_FORMAT_XML
        xml_format(),
#endif
#if BQ_FORMAT_BQZ && BQ_FORMAT_JSON
        json_lz4_format(),
#endif
#if BQ_FORMAT_BQZ && BQ_FORMAT_MSGPACK
        msgpack_lz4_format(),
#endif
    };
    return list;
}

measured_format const* find_measured_format(std::string_view name) {
    auto const list = measured_formats();
    auto const found = std::ranges::find(list, name, &measured_format::name);
    return found == list.end() ? nullptr : &*found;
}

std::vector<std::string> library_row_names(run_options const& options) {
    std::vector<std::string> result{"bq", "bq-arena", "bq-view"};
    if (options.diagnostics) {
        result.emplace_back("bq-arena-reuse");
    }
    if (find_measured_format("bqz")) {
        for (auto const n : {std::size_t{1}, options.threads}) {
            result.push_back("bq/" + std::to_string(n));
            result.push_back("bq-view/" + std::to_string(n));
        }
    }
    auto const add_names = [&](auto const& libraries) {
        for (auto const& one : libraries) {
            result.push_back(one.name);
        }
    };
    add_names(json_libraries());
    add_names(msgpack_libraries());
    add_names(xml_libraries());
    return result;
}

std::vector<std::string> library_versions() {
    std::vector<std::string> result{"barraquito"};
    std::ranges::copy(baseline_versions(), std::back_inserter(result));
    return result;
}

} // namespace bq::benchmark
