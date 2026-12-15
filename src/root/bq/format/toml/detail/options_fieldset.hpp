#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/toml/options.hpp>

#include <utility>

namespace bq::format::toml {

constexpr auto fieldset_of(type_tag<read_options>) {
    return format::detail::limits_fieldset<read_options>();
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"line_width", &write_options::line_width},
                    std::pair{"base64_line_width", &write_options::base64_line_width},
                    std::pair{"text_limit", &write_options::text_limit},
                    std::pair{"indent", &write_options::indent},
                    std::pair{"multiline_arrays", &write_options::multiline_arrays},
                    std::pair{"literal_strings", &write_options::literal_strings},
                    std::pair{"dotted_tables", &write_options::dotted_tables},
                    std::pair{"ascii", &write_options::ascii},
                    std::pair{"compact", &write_options::compact}};
}

} // namespace bq::format::toml
