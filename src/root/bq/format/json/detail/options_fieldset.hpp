#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/json/options.hpp>

#include <utility>

namespace bq::format::json {

constexpr auto fieldset_of(type_tag<read_options>) {
    return format::detail::limits_fieldset<read_options>();
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"indent", &write_options::indent},
                    std::pair{"text_limit", &write_options::text_limit},
                    std::pair{"ascii", &write_options::ascii},
                    std::pair{"final_newline", &write_options::final_newline},
                    std::pair{"line_ending", &write_options::line_ending},
                    std::pair{"flow_width", &write_options::flow_width}};
}

} // namespace bq::format::json
