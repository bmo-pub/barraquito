#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/csv/options.hpp>
#include <bq/format/detail/options_fieldset.hpp>

#include <array>
#include <utility>

namespace bq::format::csv {

constexpr std::array<format::detail::enumerator_text<csv::quoting>, 2>
enumerators(type_tag<csv::quoting>) {
    return {{{"minimal", quoting::minimal}, {"all", quoting::all}}};
}

using format::detail::decode_tree;

constexpr auto fieldset_of(type_tag<read_options>) {
    return fieldset{std::pair{"header", &read_options::header},
                    std::pair{"separator", &read_options::separator},
                    std::pair{"quote", &read_options::quote},
                    std::pair{"max_entries", &read_options::max_entries}};
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"header", &write_options::header},
                    std::pair{"separator", &write_options::separator},
                    std::pair{"quote", &write_options::quote},
                    std::pair{"line_ending", &write_options::line_ending},
                    std::pair{"quoting", &write_options::quoting},
                    std::pair{"bom", &write_options::bom}};
}

} // namespace bq::format::csv
