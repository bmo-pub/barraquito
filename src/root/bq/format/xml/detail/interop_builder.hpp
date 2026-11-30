#pragma once

#include <bq/format/detail/document.hpp>
#include <bq/format/xml/detail/expat.hpp>
#include <bq/format/xml/detail/handler.hpp>
#include <bq/format/xml/detail/names.hpp>
#include <bq/format/xml/detail/start_tag.hpp>
#include <bq/format/xml/error.hpp>

#include <expat.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace bq::format::xml::detail {

inline constexpr std::string_view doctype_open = "<!DOCTYPE";

// Text comes from Expat's default handler, which does not expand references.
template <format::detail::document Tree>
class interop_builder {
public:
    template <class Options>
    interop_builder(Tree root, Options const& options)
        : root_(std::move(root)), state_(root_, options.max_depth, options.max_entries),
          drop_whitespace_(options.whitespace == decltype(options.whitespace)::drop),
          drop_comments_(options.comments == decltype(options.comments)::drop) {}

    void attach(XML_Parser parser) noexcept { parser_ = parser; }

    bool start_element(char const* name, char const**) {
        if (!state_.enter() || !add_piece()) {
            return false;
        }
        state_.top().has_child_elements = true;
        if (!state_.count()) {
            return false;
        }
        auto& element = add_child(*state_.top().tree, name);
        state_.push(element);
        return add_attributes(element);
    }

    bool end_element(char const*) {
        auto& frame = state_.top();
        if (frame.has_child_elements) {
            if (!add_piece()) {
                return false;
            }
        } else {
            assign(*frame.tree, state_.text());
            state_.clear_text();
        }
        state_.pop();
        return true;
    }

    bool default_text(std::string_view text) {
        if (capturing_tag_) {
            tag_.append(text);
        } else if (in_doctype_) {
            doctype_.append(text);
        } else if (state_.in_document_root() && text.starts_with(doctype_open)) {
            in_doctype_ = true;
            doctype_.assign(text.substr(doctype_open.size()));
            return add_piece();
        } else {
            state_.append_text(text);
        }
        return true;
    }

    bool comment(std::string_view data) {
        if (in_doctype_) {
            XML_DefaultCurrent(parser_);
            return true;
        }
        return drop_comments_ || add_markup(names::comment, data);
    }

    bool processing_instruction(char const* target, char const* data) {
        if (in_doctype_) {
            XML_DefaultCurrent(parser_);
            return true;
        }
        key_.assign(1, names::processing_instruction_prefix).append(target);
        return add_markup(key_, data);
    }

    bool xml_declaration(char const* version, char const* encoding, int standalone) {
        if (version == nullptr) {
            return true;
        }
        if (!state_.count()) {
            return false;
        }
        std::string payload = "version=\"";
        payload.append(version).append("\"");
        if (encoding != nullptr && is_ascii_case_equal(encoding, "UTF-8")) {
            payload.append(" encoding=\"").append(encoding).append("\"");
        }
        if (standalone != -1) {
            payload.append(standalone == 1 ? " standalone=\"yes\"" : " standalone=\"no\"");
        }
        assign(add_child(root_, names::declaration), payload);
        return true;
    }

    bool end_doctype() {
        in_doctype_ = false;
        if (!state_.count()) {
            return false;
        }
        assign(add_child(root_, names::doctype), doctype_);
        return true;
    }

    bool end_document() { return add_piece(); }

    bq::format::xml::read_errc failure() const noexcept { return state_.failure(); }

    Tree result() && { return std::move(root_); }

private:
    // A kept comment or PI ends the text piece, so its element takes `#` pieces.
    bool add_markup(std::string_view key, std::string_view payload) {
        if (!add_piece()) {
            return false;
        }
        state_.top().has_child_elements = true;
        if (!state_.count()) {
            return false;
        }
        assign(add_child(*state_.top().tree, key), payload);
        return true;
    }

    bool add_piece() {
        auto const text = state_.text();
        if (text.empty()) {
            return true;
        }
        if (drop_whitespace_ && is_whitespace_only(text)) {
            state_.clear_text();
            return true;
        }
        if (!state_.count()) {
            return false;
        }
        assign(add_child(*state_.top().tree, names::text), text);
        state_.clear_text();
        return true;
    }

    // Only the XML attributes in the start tag, so `<!ATTLIST>` defaults are omitted.
    bool add_attributes(Tree& element) {
        tag_.clear();
        capturing_tag_ = true;
        XML_DefaultCurrent(parser_);
        capturing_tag_ = false;
        auto const lexed = raw_attributes(tag_);
        if (!lexed || lexed->size() * 2 !=
                          static_cast<std::size_t>(XML_GetSpecifiedAttributeCount(parser_))) {
            return state_.fail(bq::format::xml::read_errc::syntax);
        }
        if (lexed->empty()) {
            return true;
        }
        if (!state_.count()) {
            return false;
        }
        auto& attribute_entry = add_child(element, names::attributes);
        for (auto const& [name, value] : *lexed) {
            if (!state_.count()) {
                return false;
            }
            assign(add_child(attribute_entry, name), value);
        }
        return true;
    }

    Tree root_;
    handler_state<Tree> state_;
    XML_Parser parser_ = nullptr;
    std::string tag_;
    std::string doctype_;
    std::string key_;
    bool drop_whitespace_;
    bool drop_comments_;
    bool capturing_tag_ = false;
    bool in_doctype_ = false;
};

} // namespace bq::format::xml::detail
