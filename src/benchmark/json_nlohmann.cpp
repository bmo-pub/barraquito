#if BQ_BENCHMARK_NLOHMANN_JSON

#include "libraries.hpp"

#include <nlohmann/json.hpp>

namespace bq::benchmark {

namespace {

using json = nlohmann::json;

#define STRINGIFY_VERSION(major, minor, patch) #major "." #minor "." #patch
#define VERSION_TEXT(major, minor, patch) STRINGIFY_VERSION(major, minor, patch)

std::optional<std::string_view> b64_text(json const& value) {
    if (value.is_object() && value.size() == 1 && value.begin().key() == "$b64" &&
        value.begin()->is_string()) {
        return value.begin()->get_ref<std::string const&>();
    }
    return std::nullopt;
}

constexpr auto for_each_child = [](json const& value, auto const& visit) {
    if (value.is_structured()) {
        for (auto const& child : value) {
            visit(child);
        }
    }
};

json parse(std::string_view text) {
    return json::parse(text, nullptr, false);
}

} // namespace

text_library nlohmann_library() {
    return {
        .name = "nlohmann",
        .version = VERSION_TEXT(NLOHMANN_JSON_VERSION_MAJOR, NLOHMANN_JSON_VERSION_MINOR,
                                NLOHMANN_JSON_VERSION_PATCH),
        .read =
            [](std::string_view text) {
                auto const value = parse(text);
                if (value.is_discarded()) {
                    return false;
                }
                decode_payloads(value, b64_text, for_each_child);
                return true;
            },
        .bind_write =
            [](std::string_view text) -> bound_write {
                auto value = std::make_shared<json const>(parse(text));
                if (value->is_discarded()) {
                    return {};
                }
                return [value](written const& then) {
                    auto const out = value->dump();
                    then(std::as_bytes(std::span(out)));
                    return !out.empty();
                };
            },
    };
}

} // namespace bq::benchmark

#endif
