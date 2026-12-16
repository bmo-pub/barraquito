#include "libraries.hpp"

#include <boost/json/src.hpp>
#include <boost/version.hpp>

#include <optional>

namespace bq::benchmark {

namespace {

namespace json = boost::json;

std::optional<std::string_view> b64_text(json::value const& value) {
    auto const* object = value.if_object();
    if (object && object->size() == 1 && object->begin()->key() == "$b64" &&
        object->begin()->value().is_string()) {
        return std::string_view(object->begin()->value().get_string());
    }
    return std::nullopt;
}

constexpr auto for_each_child = [](json::value const& value, auto const& visit) {
    if (auto const* object = value.if_object()) {
        for (auto const& member : *object) {
            visit(member.value());
        }
    } else if (auto const* array = value.if_array()) {
        for (auto const& element : *array) {
            visit(element);
        }
    }
};

std::optional<json::value> parse(std::string_view text, json::storage_ptr storage = {}) {
    boost::system::error_code error;
    json::parse_options options;
    options.max_depth = 1024;
    auto value = json::parse(text, error, std::move(storage), options);
    if (error) {
        return std::nullopt;
    }
    return value;
}

bool read(std::string_view text, json::storage_ptr storage = {}) {
    auto const value = parse(text, std::move(storage));
    if (!value) {
        return false;
    }
    decode_payloads(*value, b64_text, for_each_child);
    return true;
}

} // namespace

text_library boost_json_library() {
    return {
        .name = "boost.json",
        .version = BOOST_LIB_VERSION,
        .read = [](std::string_view text) { return read(text); },
        .bind_write =
            [](std::string_view text) -> bound_write {
                auto value = parse(text);
                if (!value) {
                    return {};
                }
                return [value = std::make_shared<json::value const>(std::move(*value))](
                           written const& then) {
                    auto const out = json::serialize(*value);
                    then(std::as_bytes(std::span(out)));
                    return !out.empty();
                };
            },
    };
}

// Boost.JSON's documented fast path: the DOM in a monotonic_resource that dies with it.
text_library boost_json_arena_library() {
    return {
        .name = "boost.json-arena",
        .version = BOOST_LIB_VERSION,
        .read =
            [](std::string_view text) {
                return read(text, json::make_shared_resource<json::monotonic_resource>());
            },
        .bind_write = {},
    };
}

} // namespace bq::benchmark
