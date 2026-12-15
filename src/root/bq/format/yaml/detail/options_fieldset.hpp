#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/yaml/options.hpp>

#include <utility>

namespace bq::format::yaml {

constexpr auto fieldset_of(type_tag<read_options>) {
    return fieldset{std::pair{"max_depth", &read_options::max_depth},
                    std::pair{"max_entries", &read_options::max_entries},
                    std::pair{"dereference", &read_options::dereference}};
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"indent", &write_options::indent},
                    std::pair{"indentless_sequences", &write_options::indentless_sequences},
                    std::pair{"line_width", &write_options::line_width},
                    std::pair{"max_plain_size", &write_options::max_plain_size},
                    std::pair{"base64_line_width", &write_options::base64_line_width},
                    std::pair{"text_limit", &write_options::text_limit},
                    std::pair{"plain_yaml11_words", &write_options::plain_yaml11_words},
                    std::pair{"ascii", &write_options::ascii},
                    std::pair{"line_ending", &write_options::line_ending},
                    std::pair{"flow_width", &write_options::flow_width}};
}

} // namespace bq::format::yaml
