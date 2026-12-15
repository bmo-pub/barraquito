#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/xml/options.hpp>

#include <array>
#include <utility>

namespace bq::format::xml {

constexpr std::array<format::detail::enumerator_text<xml::whitespace>, 2>
enumerators(type_tag<xml::whitespace>) {
    return {{{"keep", xml::whitespace::keep}, {"drop", xml::whitespace::drop}}};
}

constexpr std::array<format::detail::enumerator_text<xml::comments>, 2>
enumerators(type_tag<xml::comments>) {
    return {{{"keep", xml::comments::keep}, {"drop", xml::comments::drop}}};
}

using format::detail::decode_tree;

constexpr auto fieldset_of(type_tag<read_options>) {
    return fieldset{std::pair{"max_depth", &read_options::max_depth},
                    std::pair{"max_entries", &read_options::max_entries},
                    std::pair{"whitespace", &read_options::whitespace},
                    std::pair{"comments", &read_options::comments}};
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"indent", &write_options::indent},
                    std::pair{"text_limit", &write_options::text_limit},
                    std::pair{"base64_line_width", &write_options::base64_line_width},
                    std::pair{"declaration", &write_options::declaration},
                    std::pair{"ascii", &write_options::ascii},
                    std::pair{"line_ending", &write_options::line_ending},
                    std::pair{"final_newline", &write_options::final_newline}};
}

} // namespace bq::format::xml
