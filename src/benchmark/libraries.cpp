#include "libraries.hpp"

#include <bq/base_encoding.hpp>

#ifndef BQ_BENCHMARK_RAPIDJSON
#define BQ_BENCHMARK_RAPIDJSON 0
#endif
#ifndef BQ_BENCHMARK_NLOHMANN_JSON
#define BQ_BENCHMARK_NLOHMANN_JSON 0
#endif
#ifndef BQ_BENCHMARK_MSGPACK
#define BQ_BENCHMARK_MSGPACK 0
#endif
#ifndef BQ_BENCHMARK_PUGIXML
#define BQ_BENCHMARK_PUGIXML 0
#endif

namespace bq::benchmark {

// Keep the conditions in sync with the sources that SConstruct builds: `json_*.cpp` only with
// json, `msgpack_cxx.cpp` only with msgpack, `xml_pugixml.cpp` only with xml.
#define BQ_HAS_BOOST_JSON BQ_FORMAT_JSON
#define BQ_HAS_RAPIDJSON (BQ_FORMAT_JSON && BQ_BENCHMARK_RAPIDJSON)
#define BQ_HAS_NLOHMANN (BQ_FORMAT_JSON && BQ_BENCHMARK_NLOHMANN_JSON)
#define BQ_HAS_MSGPACK_CXX (BQ_FORMAT_MSGPACK && BQ_BENCHMARK_MSGPACK)
#define BQ_HAS_PUGIXML (BQ_FORMAT_XML && BQ_BENCHMARK_PUGIXML)

#if BQ_HAS_BOOST_JSON
text_library boost_json_library();
text_library boost_json_arena_library();
#endif
#if BQ_HAS_RAPIDJSON
text_library rapidjson_library();
#endif
#if BQ_HAS_NLOHMANN
text_library nlohmann_library();
#endif
#if BQ_HAS_MSGPACK_CXX
binary_library msgpack_cxx_library();
#endif
#if BQ_HAS_PUGIXML
text_library pugixml_library();
#endif

std::vector<text_library> json_libraries() {
    std::vector<text_library> result;
#if BQ_HAS_BOOST_JSON
    result.push_back(boost_json_library());
    result.push_back(boost_json_arena_library());
#endif
#if BQ_HAS_RAPIDJSON
    result.push_back(rapidjson_library());
#endif
#if BQ_HAS_NLOHMANN
    result.push_back(nlohmann_library());
#endif
    return result;
}

std::vector<binary_library> msgpack_libraries() {
    std::vector<binary_library> result;
#if BQ_HAS_MSGPACK_CXX
    result.push_back(msgpack_cxx_library());
#endif
    return result;
}

std::vector<text_library> xml_libraries() {
    std::vector<text_library> result;
#if BQ_HAS_PUGIXML
    result.push_back(pugixml_library());
#endif
    return result;
}

namespace {

template <class Library>
void add_versions(std::vector<Library> const& libraries, std::vector<std::string>& out) {
    for (auto const& one : libraries) {
        if (!one.name.ends_with("-arena")) {
            out.push_back(one.name + " " + one.version);
        }
    }
}

std::string missing(bool has_format, char const* format, bool has_dependency,
                    char const* dependency) {
    if (!has_format) {
        return std::string("format ") + format + " not built";
    }
    return has_dependency ? std::string() : std::string(dependency) + " not found";
}

} // namespace

std::vector<std::string> baseline_versions() {
    std::vector<std::string> result;
    add_versions(json_libraries(), result);
    add_versions(msgpack_libraries(), result);
    add_versions(xml_libraries(), result);
    return result;
}

std::vector<std::string> missing_baselines() {
    struct known {
        char const* name;
        std::string why;
    };
    known const all[] = {
        {"boost.json", missing(BQ_FORMAT_JSON, "json", true, "")},
        {"rapidjson", missing(BQ_FORMAT_JSON, "json", BQ_BENCHMARK_RAPIDJSON, "package rapidjson")},
        {"nlohmann",
         missing(BQ_FORMAT_JSON, "json", BQ_BENCHMARK_NLOHMANN_JSON, "package nlohmann_json")},
        {"msgpack-cxx",
         missing(BQ_FORMAT_MSGPACK, "msgpack", BQ_BENCHMARK_MSGPACK, "package msgpack")},
        {"pugixml", missing(BQ_FORMAT_XML, "xml", BQ_BENCHMARK_PUGIXML, "package pugixml")},
    };
    std::vector<std::string> result;
    for (auto const& one : all) {
        if (!one.why.empty()) {
            result.push_back(std::string(one.name) + " (" + one.why + ")");
        }
    }
    return result;
}

bool decode_base64(std::string_view text, bytes& out) {
    auto const size = bq::base_decoded_size<bq::base64>(text);
    if (!size) {
        out.clear();
        return false;
    }
    out.resize(*size);
    return bq::base_decode<bq::base64>(text, std::span(out)).has_value();
}

} // namespace bq::benchmark
