#pragma once

#include <bq/format/detail/text_check.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/error.hpp>

#include <expat.h>

#include <algorithm>
#include <climits>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string_view>

static_assert(XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION == 11,
              "bq::xml needs the vendored Expat 2.11 (dep/expat), not a system expat.h");

namespace bq::format::xml::detail {

// Test hook: the reader feeds the input in chunks of at most this many bytes.
inline std::size_t chunk_size = INT_MAX;

struct position {
    std::size_t offset;
    std::size_t line;
    std::size_t column;
};

inline position current_position(XML_Parser parser) noexcept {
    return {static_cast<std::size_t>(std::max<std::int64_t>(XML_GetCurrentByteIndex64(parser), 0)),
            static_cast<std::size_t>(XML_GetCurrentLineNumber64(parser)),
            static_cast<std::size_t>(XML_GetCurrentColumnNumber64(parser)) + 1};
}

// Handlers return false to stop the parser; `failure()` then names the code (ADR 0035).
// A handler takes either the decoded text (`character_data`) or the raw markup that no other
// callback takes (`default_text`, Expat's default handler, which does not expand references).
template <class H>
concept expat_handler = requires(H& handler, char const* text, char const** attributes) {
    { handler.start_element(text, attributes) } -> std::same_as<bool>;
    { handler.end_element(text) } -> std::same_as<bool>;
    { handler.failure() } -> std::same_as<bq::format::xml::read_errc>;
} && (requires(H& handler, std::string_view text) {
    { handler.character_data(text) } -> std::same_as<bool>;
} || requires(H& handler, std::string_view text) {
    { handler.default_text(text) } -> std::same_as<bool>;
});

inline bool starts_as_utf16(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\0<"sv) || input.starts_with("<\0"sv);
}

template <expat_handler Handler>
class expat_reader {
public:
    expat_reader(std::string_view input, Handler& handler) : input_(input), handler_(handler) {}

    std::optional<bq::format::xml::read_error> parse() {
        std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> owner(
            XML_ParserCreate(nullptr), &XML_ParserFree);
        if (!owner) {
            throw std::bad_alloc();
        }
        parser_ = owner.get();
        install();
        XML_Status status = XML_STATUS_OK;
        std::size_t const step = std::clamp<std::size_t>(chunk_size, 1, INT_MAX);
        std::size_t at = 0;
        do {
            std::size_t const size = std::min(step, input_.size() - at);
            bool const last = at + size == input_.size();
            status = XML_Parse(parser_, input_.data() + at, static_cast<int>(size), last);
            at += size;
        } while (status == XML_STATUS_OK && at < input_.size());
        if (exception_) {
            std::rethrow_exception(exception_);
        }
        if (status == XML_STATUS_OK) {
            return end_document();
        }
        return error(XML_GetErrorCode(parser_));
    }

private:
    void install() {
        XML_SetUserData(parser_, this);
        XML_SetElementHandler(parser_, &on_start_element, &on_end_element);
        if constexpr (requires { handler_.character_data(std::string_view()); }) {
            XML_SetCharacterDataHandler(parser_, &on_character_data);
        } else {
            XML_SetDefaultHandler(parser_, &on_default);
        }
        if constexpr (requires { handler_.end_doctype(); }) {
            XML_SetEndDoctypeDeclHandler(parser_, &on_end_doctype);
        }
        if constexpr (requires { handler_.comment(std::string_view()); }) {
            XML_SetCommentHandler(parser_, &on_comment);
        }
        if constexpr (requires { handler_.processing_instruction(nullptr, nullptr); }) {
            XML_SetProcessingInstructionHandler(parser_, &on_processing_instruction);
        }
        XML_SetXmlDeclHandler(parser_, &on_xml_declaration);
        if constexpr (requires { handler_.external_entity_reference(); }) {
            XML_SetExternalEntityRefHandler(parser_, &on_external_entity_reference);
        }
        if constexpr (requires { handler_.skipped_entity(); }) {
            XML_SetSkippedEntityHandler(parser_, &on_skipped_entity);
        }
        if constexpr (requires { handler_.attach(parser_); }) {
            handler_.attach(parser_);
        }
    }

    std::optional<bq::format::xml::read_error> end_document() {
        if constexpr (requires { handler_.end_document(); }) {
            if (!handler_.end_document()) {
                return at(handler_.failure(), current_position(parser_));
            }
        }
        return std::nullopt;
    }

    bq::format::xml::read_error error(XML_Error code) const {
        using bq::format::xml::read_errc;
        if (code == XML_ERROR_NO_MEMORY) {
            throw std::bad_alloc();
        }
        if (code == XML_ERROR_ABORTED && stopped_at_) {
            return at(handler_.failure(), *stopped_at_);
        }
        position const where = current_position(parser_);
        return at(errc_of(code, where.offset), where);
    }

    bq::format::xml::read_errc errc_of(XML_Error code, std::size_t offset) const noexcept {
        using bq::format::xml::read_errc;
        switch (code) {
        case XML_ERROR_INVALID_TOKEN:
        case XML_ERROR_PARTIAL_CHAR:
            if (is_utf8_input() && !starts_utf8_sequence(offset)) {
                return read_errc::invalid_text;
            }
            return code == XML_ERROR_PARTIAL_CHAR ? read_errc::unexpected_end : read_errc::syntax;
        case XML_ERROR_NO_ELEMENTS:
        case XML_ERROR_UNCLOSED_TOKEN:
        case XML_ERROR_UNCLOSED_CDATA_SECTION:
            return read_errc::unexpected_end;
        case XML_ERROR_UNKNOWN_ENCODING:
        case XML_ERROR_INCORRECT_ENCODING:
            return read_errc::unsupported_encoding;
        case XML_ERROR_AMPLIFICATION_LIMIT_BREACH:
            return read_errc::entity_limit;
        default:
            return read_errc::syntax;
        }
    }

    bool is_utf8_input() const noexcept { return declares_utf8_ && !starts_as_utf16(input_); }

    bool starts_utf8_sequence(std::size_t offset) const noexcept {
        return offset < input_.size() && format::detail::utf8_sequence_size(input_, offset) != 0;
    }

    static bq::format::xml::read_error at(bq::format::xml::read_errc code,
                                          position where) noexcept {
        return {{code, where.offset}, where.line, where.column};
    }

    template <class Call>
    static void dispatch(void* user_data, Call call) noexcept {
        auto& reader = *static_cast<expat_reader*>(user_data);
        if (reader.stopped_at_ || reader.exception_) {
            return;
        }
        try {
            if (!call(reader)) {
                reader.stopped_at_ = current_position(reader.parser_);
                XML_StopParser(reader.parser_, XML_FALSE);
            }
        } catch (...) {
            reader.exception_ = std::current_exception();
            XML_StopParser(reader.parser_, XML_FALSE);
        }
    }

    static void XMLCALL on_start_element(void* user_data, XML_Char const* name,
                                         XML_Char const** attributes) {
        dispatch(user_data,
                 [&](expat_reader& reader) { return reader.handler_.start_element(name, attributes); });
    }

    static void XMLCALL on_end_element(void* user_data, XML_Char const* name) {
        dispatch(user_data, [&](expat_reader& reader) { return reader.handler_.end_element(name); });
    }

    static void XMLCALL on_character_data(void* user_data, XML_Char const* text, int size) {
        dispatch(user_data, [&](expat_reader& reader) {
            return reader.handler_.character_data(std::string_view(text, size));
        });
    }

    static void XMLCALL on_default(void* user_data, XML_Char const* text, int size) {
        dispatch(user_data, [&](expat_reader& reader) {
            return reader.handler_.default_text(std::string_view(text, size));
        });
    }

    static void XMLCALL on_end_doctype(void* user_data) {
        dispatch(user_data, [](expat_reader& reader) { return reader.handler_.end_doctype(); });
    }

    static void XMLCALL on_comment(void* user_data, XML_Char const* data) {
        dispatch(user_data, [&](expat_reader& reader) { return reader.handler_.comment(data); });
    }

    static void XMLCALL on_processing_instruction(void* user_data, XML_Char const* target,
                                                  XML_Char const* data) {
        dispatch(user_data, [&](expat_reader& reader) {
            return reader.handler_.processing_instruction(target, data);
        });
    }

    static int XMLCALL on_external_entity_reference(XML_Parser parser, XML_Char const*,
                                                    XML_Char const*, XML_Char const*,
                                                    XML_Char const*) {
        dispatch(XML_GetUserData(parser),
                 [](expat_reader& reader) { return reader.handler_.external_entity_reference(); });
        return XML_STATUS_OK;
    }

    static void XMLCALL on_skipped_entity(void* user_data, XML_Char const*, int) {
        dispatch(user_data, [](expat_reader& reader) { return reader.handler_.skipped_entity(); });
    }

    static void XMLCALL on_xml_declaration(void* user_data, XML_Char const* version,
                                           XML_Char const* encoding, int standalone) {
        dispatch(user_data, [&](expat_reader& reader) {
            reader.declares_utf8_ = encoding == nullptr || is_ascii_case_equal(encoding, "UTF-8");
            if constexpr (requires {
                              reader.handler_.xml_declaration(version, encoding, standalone);
                          }) {
                return reader.handler_.xml_declaration(version, encoding, standalone);
            } else {
                return true;
            }
        });
    }

    std::string_view input_;
    Handler& handler_;
    XML_Parser parser_ = nullptr;
    bool declares_utf8_ = true;
    std::optional<position> stopped_at_;
    std::exception_ptr exception_;
};

template <expat_handler Handler>
std::optional<bq::format::xml::read_error> parse(std::string_view input, Handler& handler) {
    return expat_reader<Handler>(input, handler).parse();
}

} // namespace bq::format::xml::detail
