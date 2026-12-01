#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/fields.hpp>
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

constexpr auto field_table(type_tag<read_options>) {
    return fieldset{std::pair{"max_depth", &read_options::max_depth},
                    std::pair{"max_entries", &read_options::max_entries},
                    std::pair{"whitespace", &read_options::whitespace},
                    std::pair{"comments", &read_options::comments}};
}

constexpr auto field_table(type_tag<write_options>) {
    return fieldset{std::pair{"indent", &write_options::indent}};
}

} // namespace bq::format::xml
