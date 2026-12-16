#if BQ_BENCHMARK_RAPIDJSON

#include "libraries.hpp"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace bq::benchmark {

namespace {

using value_type = rapidjson::Value;

std::string_view text_of(value_type const& value) {
    return {value.GetString(), value.GetStringLength()};
}

std::optional<std::string_view> b64_text(value_type const& value) {
    if (value.IsObject() && value.MemberCount() == 1 &&
        text_of(value.MemberBegin()->name) == "$b64" && value.MemberBegin()->value.IsString()) {
        return text_of(value.MemberBegin()->value);
    }
    return std::nullopt;
}

constexpr auto for_each_child = [](value_type const& value, auto const& visit) {
    if (value.IsObject()) {
        for (auto const& member : value.GetObject()) {
            visit(member.value);
        }
    } else if (value.IsArray()) {
        for (auto const& element : value.GetArray()) {
            visit(element);
        }
    }
};

bool parse(std::string_view text, rapidjson::Document& document) {
    document.Parse(text.data(), text.size());
    return !document.HasParseError();
}

} // namespace

text_library rapidjson_library() {
    return {
        .name = "rapidjson",
        .version = RAPIDJSON_VERSION_STRING "+git",
        .read =
            [](std::string_view text) {
                rapidjson::Document document;
                if (!parse(text, document)) {
                    return false;
                }
                decode_payloads<value_type>(document, b64_text, for_each_child);
                return true;
            },
        .bind_write =
            [](std::string_view text) -> bound_write {
                auto document = std::make_shared<rapidjson::Document>();
                if (!parse(text, *document)) {
                    return {};
                }
                return [document](written const& then) {
                    rapidjson::StringBuffer buffer;
                    rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
                    bool const ok = document->Accept(writer);
                    then(std::as_bytes(std::span(buffer.GetString(), buffer.GetSize())));
                    return ok && buffer.GetSize() > 0;
                };
            },
    };
}

} // namespace bq::benchmark

#endif
