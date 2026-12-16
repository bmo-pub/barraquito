#if BQ_BENCHMARK_PUGIXML

#include "libraries.hpp"

#include <pugixml.hpp>

#include <cstring>

namespace bq::benchmark {

namespace {

#define STRINGIFY_NUMBER(n) #n
#define NUMBER_TEXT(n) STRINGIFY_NUMBER(n)

// bq::xml with the Native Profile writes a binary Payload as element text with bq:enc="b64".
std::optional<std::string_view> b64_text(pugi::xml_node const& node) {
    if (std::strcmp(node.attribute("bq:enc").value(), "b64") == 0) {
        return std::string_view(node.child_value());
    }
    return std::nullopt;
}

constexpr auto for_each_child = [](pugi::xml_node const& node, auto const& visit) {
    for (auto child : node.children()) {
        if (child.type() == pugi::node_element) {
            visit(child);
        }
    }
};

bool parse(std::string_view text, pugi::xml_document& document) {
    return static_cast<bool>(document.load_buffer(text.data(), text.size()));
}

struct string_writer final : pugi::xml_writer {
    std::string text;
    void write(void const* data, std::size_t size) override {
        text.append(static_cast<char const*>(data), size);
    }
};

} // namespace

text_library pugixml_library() {
    return {
        .name = "pugixml",
        .version = NUMBER_TEXT(PUGIXML_VERSION),
        .read =
            [](std::string_view text) {
                pugi::xml_document document;
                if (!parse(text, document)) {
                    return false;
                }
                decode_payloads<pugi::xml_node>(document, b64_text, for_each_child);
                return true;
            },
        .bind_write =
            [](std::string_view text) -> bound_write {
                auto document = std::make_shared<pugi::xml_document>();
                if (!parse(text, *document)) {
                    return {};
                }
                return [document](written const& then) {
                    string_writer writer;
                    document->save(writer, "", pugi::format_raw);
                    then(std::as_bytes(std::span(writer.text)));
                    return !writer.text.empty();
                };
            },
    };
}

} // namespace bq::benchmark

#endif
