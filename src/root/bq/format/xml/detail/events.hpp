#pragma once

#include <bq/detail/config.hpp>
#include <bq/format/xml/error.hpp>

#include <cstddef>
#include <optional>
#include <string_view>
#include <type_traits>

namespace bq::format::xml::detail {

// Test hook: the reader feeds the input in chunks of at most this many bytes.
BQ_PUBLIC_API extern std::size_t chunk_size;

class expat_reader;

// Sends the markup of the event in progress to `event_handler::default_text`.
BQ_PUBLIC_API void default_current(expat_reader& reader);

// The number of attribute names and values that the start tag in progress sets itself.
BQ_PUBLIC_API std::size_t specified_attribute_count(expat_reader& reader);

// What the parser reports, in document order. Each call returns false to stop the parse;
// `failure()` then names the code. Text comes either decoded (`character_data`) or as the raw
// markup that no other call takes (`default_text`, which does not expand references). The
// optional calls are made only when `wanted` names them.
class BQ_PUBLIC_API event_handler {
public:
    struct optional_calls {
        bool decoded_text = true;
        bool end_doctype = false;
        bool comment = false;
        bool processing_instruction = false;
        bool external_entity_reference = false;
        bool skipped_entity = false;
    };

    explicit event_handler(optional_calls wanted) noexcept : wanted_(wanted) {}
    event_handler(event_handler const&) = delete;
    event_handler& operator=(event_handler const&) = delete;
    virtual ~event_handler();

    optional_calls const& wanted() const noexcept { return wanted_; }

    virtual void attach(expat_reader&) {}
    virtual bool start_element(char const* name, char const** attributes) = 0;
    virtual bool end_element(char const* name) = 0;
    virtual bool character_data(std::string_view) { return true; }
    virtual bool default_text(std::string_view) { return true; }
    virtual bool end_doctype() { return true; }
    virtual bool comment(std::string_view) { return true; }
    virtual bool processing_instruction(char const*, char const*) { return true; }
    virtual bool xml_declaration(char const*, char const*, int) { return true; }
    virtual bool external_entity_reference() { return true; }
    virtual bool skipped_entity() { return true; }
    virtual bool end_document() { return true; }
    virtual bq::format::xml::read_errc failure() const noexcept = 0;

private:
    optional_calls wanted_;
};

BQ_PUBLIC_API std::optional<bq::format::xml::read_error> parse(std::string_view input,
                                                               event_handler& handler);

// Forwards the events to a builder, which takes the optional calls it declares.
template <class Builder>
class builder_events final : public event_handler {
public:
    explicit builder_events(Builder& builder) noexcept
        : event_handler(calls()), builder_(builder) {}

    void attach(expat_reader& reader) override {
        if constexpr (requires { builder_.attach(reader); }) {
            builder_.attach(reader);
        }
    }

    bool start_element(char const* name, char const** attributes) override {
        return builder_.start_element(name, attributes);
    }

    bool end_element(char const* name) override { return builder_.end_element(name); }

    bool character_data(std::string_view text) override {
        return if_declared(
            [&](auto& b) -> decltype(b.character_data(text)) { return b.character_data(text); });
    }

    bool default_text(std::string_view text) override {
        return if_declared(
            [&](auto& b) -> decltype(b.default_text(text)) { return b.default_text(text); });
    }

    bool end_doctype() override {
        return if_declared([](auto& b) -> decltype(b.end_doctype()) { return b.end_doctype(); });
    }

    bool comment(std::string_view data) override {
        return if_declared([&](auto& b) -> decltype(b.comment(data)) { return b.comment(data); });
    }

    bool processing_instruction(char const* target, char const* data) override {
        return if_declared([&](auto& b) -> decltype(b.processing_instruction(target, data)) {
            return b.processing_instruction(target, data);
        });
    }

    bool xml_declaration(char const* version, char const* encoding, int standalone) override {
        return if_declared(
            [&](auto& b) -> decltype(b.xml_declaration(version, encoding, standalone)) {
                return b.xml_declaration(version, encoding, standalone);
            });
    }

    bool external_entity_reference() override {
        return if_declared([](auto& b) -> decltype(b.external_entity_reference()) {
            return b.external_entity_reference();
        });
    }

    bool skipped_entity() override {
        return if_declared(
            [](auto& b) -> decltype(b.skipped_entity()) { return b.skipped_entity(); });
    }

    bool end_document() override {
        return if_declared([](auto& b) -> decltype(b.end_document()) { return b.end_document(); });
    }

    bq::format::xml::read_errc failure() const noexcept override { return builder_.failure(); }

private:
    template <class Call>
    bool if_declared(Call const& call) {
        if constexpr (std::is_invocable_v<Call const&, Builder&>) {
            return call(builder_);
        } else {
            return true;
        }
    }

    static constexpr optional_calls calls() noexcept {
        optional_calls wanted;
        wanted.decoded_text =
            requires(Builder& b, std::string_view text) { b.character_data(text); };
        wanted.end_doctype = requires(Builder& b) { b.end_doctype(); };
        wanted.comment = requires(Builder& b, std::string_view text) { b.comment(text); };
        wanted.processing_instruction =
            requires(Builder& b, char const* text) { b.processing_instruction(text, text); };
        wanted.external_entity_reference = requires(Builder& b) { b.external_entity_reference(); };
        wanted.skipped_entity = requires(Builder& b) { b.skipped_entity(); };
        return wanted;
    }

    Builder& builder_;
};

template <class Builder>
std::optional<bq::format::xml::read_error> parse(std::string_view input, Builder& builder) {
    builder_events<Builder> handler(builder);
    return parse(input, static_cast<event_handler&>(handler));
}

} // namespace bq::format::xml::detail
