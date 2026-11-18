#pragma once

#include <bq/format/detail/interop.hpp>
#include <bq/format/detail/interop_walker.hpp>
#include <bq/format/yaml/detail/core_schema.hpp>
#include <bq/format/yaml/detail/scalar_style.hpp>

#include <cstddef>
#include <span>
#include <string_view>

namespace bq::detail::yaml {

using object_format::emitted;
using object_format::invalid_value;

// Spells the shared Interop walker's events as YAML: a type is written as a tag unless the token,
// written plain, reads back under the Core schema as that type.
template <class Emitter>
class interop_sink {
public:
    explicit interop_sink(Emitter& emitter) : emitter_(emitter) {}

    object_format::interop_failure begin_mapping(std::string_view tag, std::string_view anchor) {
        return emitted(emitter_.begin_mapping(tag, anchor));
    }

    object_format::interop_failure end_mapping() { return emitted(emitter_.end_mapping()); }

    object_format::interop_failure member_name(std::string_view name) {
        return is_text(name) ? emitted(emitter_.member_name(name))
                             : emitted(emitter_.binary_key(bytes_of(name)));
    }

    object_format::interop_failure begin_sequence(std::string_view tag, std::string_view anchor) {
        return emitted(emitter_.begin_sequence(tag, anchor));
    }

    object_format::interop_failure end_sequence() { return emitted(emitter_.end_sequence()); }

    object_format::interop_failure scalar(std::string_view text, std::string_view type,
                                          std::string_view anchor) {
        namespace types = object_format::interop::types;
        emitter_.anchor(anchor);
        if (type == types::bytes || (type.empty() && !is_text(text))) {
            return emitted(emitter_.bytes(bytes_of(text)));
        }
        if (!is_text(text)) {
            return invalid_value;
        }
        if (type.empty()) {
            return emitted(emitter_.scalar(object_format::token_kind::string, text));
        }
        if (type == types::binary_text) {
            return emitted(emitter_.tagged_string(type, text));
        }
        auto const read_type = core_type(text);
        if (type == types::null && text.empty()) {
            return emitted(emitter_.empty_null());
        }
        if (type == types::number) {
            return read_type == types::integer || read_type == types::floating
                       ? emitted(emitter_.plain_scalar(text))
                       : invalid_value;
        }
        return read_type == type ? emitted(emitter_.plain_scalar(text))
                                 : emitted(emitter_.tagged_scalar(type, text));
    }

    object_format::interop_failure alias(std::string_view name) {
        return emitted(emitter_.alias(name));
    }

    object_format::interop_failure alias_name(std::string_view name) {
        return emitted(emitter_.alias_key(name));
    }

    object_format::interop_failure merge_key_name() { return emitted(emitter_.merge_key()); }

private:
    static std::span<std::byte const> bytes_of(std::string_view text) noexcept {
        return std::as_bytes(std::span(text));
    }

    Emitter& emitter_;
};

} // namespace bq::detail::yaml
