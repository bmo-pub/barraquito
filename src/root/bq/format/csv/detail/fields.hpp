#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/csv/options.hpp>
#include <bq/format/detail/fields.hpp>

#include <array>
#include <utility>

namespace bq::format::csv {

constexpr std::array<format::detail::enumerator_text<csv::line_ending>, 2>
enumerators(type_tag<csv::line_ending>) {
    return {{{"crlf", line_ending::crlf}, {"lf", line_ending::lf}}};
}

constexpr std::array<format::detail::enumerator_text<csv::quoting>, 2>
enumerators(type_tag<csv::quoting>) {
    return {{{"minimal", quoting::minimal}, {"all", quoting::all}}};
}

using format::detail::decode_tree;

constexpr auto field_table(type_tag<read_options>) {
    return fieldset{std::pair{"header", &read_options::header},
                    std::pair{"separator", &read_options::separator},
                    std::pair{"max_entries", &read_options::max_entries}};
}

constexpr auto field_table(type_tag<write_options>) {
    return fieldset{std::pair{"header", &write_options::header},
                    std::pair{"separator", &write_options::separator},
                    std::pair{"line_ending", &write_options::line_ending},
                    std::pair{"quoting", &write_options::quoting}};
}

} // namespace bq::format::csv
