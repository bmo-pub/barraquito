#pragma once

#include <bq/format/detail/interop.hpp>
#include <bq/format/detail/interop_walker.hpp>
#include <bq/format/json/detail/text_check.hpp>

#include <string_view>

namespace bq::detail::json {

using object_format::emitted;
using object_format::invalid_value;

// Spells the shared Interop walker's events as JSON: no tags, anchors or aliases, and only the
// scalar types JSON has.
template <class Emitter>
class interop_sink {
public:
    explicit interop_sink(Emitter& emitter) : emitter_(emitter) {}

    object_format::interop_failure begin_mapping(std::string_view tag, std::string_view anchor) {
        return tag.empty() && anchor.empty() ? emitted(emitter_.begin_mapping()) : invalid_value;
    }

    object_format::interop_failure end_mapping() { return emitted(emitter_.end_mapping()); }

    object_format::interop_failure member_name(std::string_view name) {
        return is_wtf8(name) ? emitted(emitter_.member_name(name)) : invalid_text;
    }

    object_format::interop_failure begin_sequence(std::string_view tag, std::string_view anchor) {
        return tag.empty() && anchor.empty() ? emitted(emitter_.begin_sequence()) : invalid_value;
    }

    object_format::interop_failure end_sequence() { return emitted(emitter_.end_sequence()); }

    object_format::interop_failure scalar(std::string_view text, std::string_view type,
                                          std::string_view anchor) {
        namespace types = object_format::interop::types;
        if (!anchor.empty()) {
            return invalid_value;
        }
        if (type.empty()) {
            return is_wtf8(text) ? emitted(emitter_.scalar(object_format::token_kind::string, text))
                                 : invalid_text;
        }
        if (type == types::null) {
            return emitted(
                emitter_.scalar(object_format::token_kind::null, std::string_view("null")));
        }
        if (type == types::number || type == types::integer || type == types::floating) {
            return is_number_token(text)
                       ? emitted(emitter_.scalar(object_format::token_kind::number, text))
                       : invalid_value;
        }
        if (type == types::boolean && (text == "true" || text == "false")) {
            return emitted(emitter_.scalar(text == "true" ? object_format::token_kind::true_value
                                                          : object_format::token_kind::false_value,
                                           text));
        }
        return invalid_value;
    }

    object_format::interop_failure alias(std::string_view) { return invalid_value; }
    object_format::interop_failure alias_name(std::string_view) { return invalid_value; }
    object_format::interop_failure merge_key_name() { return invalid_value; }

private:
    static constexpr auto invalid_text = object_format::interop_failure::invalid_text;

    Emitter& emitter_;
};

} // namespace bq::detail::json
