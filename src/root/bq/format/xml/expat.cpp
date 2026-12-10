#include <bq/format/detail/text_check.hpp>
#include <bq/format/xml/detail/events.hpp>
#include <bq/format/xml/detail/syntax.hpp>
#include <bq/format/xml/error.hpp>

#include <expat.h>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <optional>
#include <string_view>

static_assert(XML_MAJOR_VERSION > 2 || (XML_MAJOR_VERSION == 2 && XML_MINOR_VERSION >= 9),
              "bq::xml needs Expat 2.9.0 or newer (XML_GetCurrentByteIndex64)");

namespace bq::format::xml::detail {

std::size_t chunk_size = INT_MAX;

event_handler::~event_handler() = default;

namespace {

struct position {
    std::size_t offset;
    std::size_t line;
    std::size_t column;
};

position current_position(XML_Parser parser) noexcept {
    return {static_cast<std::size_t>(std::max<std::int64_t>(XML_GetCurrentByteIndex64(parser), 0)),
            static_cast<std::size_t>(XML_GetCurrentLineNumber64(parser)),
            static_cast<std::size_t>(XML_GetCurrentColumnNumber64(parser)) + 1};
}

bool starts_as_utf16(std::string_view input) noexcept {
    using namespace std::string_view_literals;
    return input.starts_with("\xFE\xFF"sv) || input.starts_with("\xFF\xFE"sv) ||
           input.starts_with("\0<"sv) || input.starts_with("<\0"sv);
}

} // namespace

class expat_reader {
public:
    expat_reader(std::string_view input, event_handler& handler)
        : input_(input), handler_(handler) {}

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

    void default_current() { XML_DefaultCurrent(parser_); }

    std::size_t specified_attribute_count() {
        return static_cast<std::size_t>(XML_GetSpecifiedAttributeCount(parser_));
    }

private:
    void install() {
        auto const& wanted = handler_.wanted();
        XML_SetUserData(parser_, this);
        XML_SetElementHandler(parser_, &on_start_element, &on_end_element);
        if (wanted.decoded_text) {
            XML_SetCharacterDataHandler(parser_, &on_character_data);
        } else {
            XML_SetDefaultHandler(parser_, &on_default);
        }
        if (wanted.end_doctype) {
            XML_SetEndDoctypeDeclHandler(parser_, &on_end_doctype);
        }
        if (wanted.comment) {
            XML_SetCommentHandler(parser_, &on_comment);
        }
        if (wanted.processing_instruction) {
            XML_SetProcessingInstructionHandler(parser_, &on_processing_instruction);
        }
        XML_SetXmlDeclHandler(parser_, &on_xml_declaration);
        if (wanted.external_entity_reference) {
            XML_SetExternalEntityRefHandler(parser_, &on_external_entity_reference);
        }
        if (wanted.skipped_entity) {
            XML_SetSkippedEntityHandler(parser_, &on_skipped_entity);
        }
        handler_.attach(*this);
    }

    std::optional<bq::format::xml::read_error> end_document() {
        if (!handler_.end_document()) {
            return at(handler_.failure(), current_position(parser_));
        }
        return std::nullopt;
    }

    bq::format::xml::read_error error(XML_Error code) const {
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
            if (!call(reader.handler_)) {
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
                 [&](event_handler& handler) { return handler.start_element(name, attributes); });
    }

    static void XMLCALL on_end_element(void* user_data, XML_Char const* name) {
        dispatch(user_data, [&](event_handler& handler) { return handler.end_element(name); });
    }

    static void XMLCALL on_character_data(void* user_data, XML_Char const* text, int size) {
        dispatch(user_data, [&](event_handler& handler) {
            return handler.character_data(std::string_view(text, size));
        });
    }

    static void XMLCALL on_default(void* user_data, XML_Char const* text, int size) {
        dispatch(user_data, [&](event_handler& handler) {
            return handler.default_text(std::string_view(text, size));
        });
    }

    static void XMLCALL on_end_doctype(void* user_data) {
        dispatch(user_data, [](event_handler& handler) { return handler.end_doctype(); });
    }

    static void XMLCALL on_comment(void* user_data, XML_Char const* data) {
        dispatch(user_data, [&](event_handler& handler) { return handler.comment(data); });
    }

    static void XMLCALL on_processing_instruction(void* user_data, XML_Char const* target,
                                                  XML_Char const* data) {
        dispatch(user_data, [&](event_handler& handler) {
            return handler.processing_instruction(target, data);
        });
    }

    static int XMLCALL on_external_entity_reference(XML_Parser parser, XML_Char const*,
                                                    XML_Char const*, XML_Char const*,
                                                    XML_Char const*) {
        dispatch(XML_GetUserData(parser),
                 [](event_handler& handler) { return handler.external_entity_reference(); });
        return XML_STATUS_OK;
    }

    static void XMLCALL on_skipped_entity(void* user_data, XML_Char const*, int) {
        dispatch(user_data, [](event_handler& handler) { return handler.skipped_entity(); });
    }

    static void XMLCALL on_xml_declaration(void* user_data, XML_Char const* version,
                                           XML_Char const* encoding, int standalone) {
        dispatch(user_data, [&](event_handler& handler) {
            static_cast<expat_reader*>(user_data)->declares_utf8_ =
                encoding == nullptr || is_ascii_case_equal(encoding, "UTF-8");
            return handler.xml_declaration(version, encoding, standalone);
        });
    }

    std::string_view input_;
    event_handler& handler_;
    XML_Parser parser_ = nullptr;
    bool declares_utf8_ = true;
    std::optional<position> stopped_at_;
    std::exception_ptr exception_;
};

void default_current(expat_reader& reader) {
    reader.default_current();
}

std::size_t specified_attribute_count(expat_reader& reader) {
    return reader.specified_attribute_count();
}

std::optional<bq::format::xml::read_error> parse(std::string_view input, event_handler& handler) {
    return expat_reader(input, handler).parse();
}

} // namespace bq::format::xml::detail
