#include "bq_rows.hpp"
#include "libraries.hpp"

#include <bq/doc_view.hpp>
#include <bq/format/bqd.hpp>
#if BQ_FORMAT_MSGPACK
#include <bq/format/msgpack.hpp>
#endif
#if BQ_FORMAT_CBOR
#include <bq/format/cbor.hpp>
#endif
#if BQ_FORMAT_BSON
#include <bq/format/bson.hpp>
#endif
#if BQ_FORMAT_JSON
#include <bq/format/json.hpp>
#endif
#if BQ_FORMAT_XML
#include <bq/format/xml.hpp>
#endif

#include <span>
#include <string>

namespace bq::benchmark {

measured_format bqd_format() {
    auto result = plain_format<bq::bqd, bytes>("bqd");
    result.add_rows = [](std::string_view name, stem const& s, groups& out) {
        auto const file = add_bq_rows<bq::bqd, bytes>(name, s, out);
        add_arena_reuse_row<bq::bqd>(name, file, s, out);
        out.load.rows.push_back(
            {std::string(name) + ":bq-view", [file] {
                 using options = read_options_of<decltype(bq::bqd)>;
                 auto const result =
                     bq::bqd.view(std::span<std::byte const>(*file), unlimited<options>());
                 do_not_optimize(&result);
                 return result.has_value();
             }});
    };
    return result;
}

#if BQ_FORMAT_MSGPACK
measured_format msgpack_format() {
    auto result = plain_format<bq::msgpack, bytes>("msgpack");
    result.add_rows = [](std::string_view name, stem const& s, groups& out) {
        auto const file = add_bq_rows<bq::msgpack, bytes>(name, s, out);
        add_arena_reuse_row<bq::msgpack>(name, file, s, out);
        add_library_rows(msgpack_libraries(), name, file, out);
    };
    return result;
}
#endif

#if BQ_FORMAT_CBOR
measured_format cbor_format() {
    return plain_format<bq::cbor, bytes>("cbor");
}
#endif

#if BQ_FORMAT_BSON
measured_format bson_format() {
    return plain_format<bq::bson, bytes>("bson");
}
#endif

#if BQ_FORMAT_JSON
measured_format json_format() {
    auto result = plain_format<bq::json, std::string>("json");
    result.add_rows = [](std::string_view name, stem const& s, groups& out) {
        add_library_rows(json_libraries(), name, add_bq_rows<bq::json, std::string>(name, s, out),
                         out);
    };
    return result;
}
#endif

#if BQ_FORMAT_XML
measured_format xml_format() {
    auto result = plain_format<bq::xml, std::string>("xml");
    result.add_rows = [](std::string_view name, stem const& s, groups& out) {
        add_library_rows(xml_libraries(), name, add_bq_rows<bq::xml, std::string>(name, s, out),
                         out);
    };
    return result;
}
#endif

} // namespace bq::benchmark
