#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/fields.hpp>
#include <bq/format/ue_ini/options.hpp>

#include <utility>

namespace bq::format::ue_ini {

constexpr auto field_table(type_tag<read_options>) {
    return fieldset{std::pair{"max_entries", &read_options::max_entries}};
}

constexpr auto field_table(type_tag<write_options>) {
    return fieldset{std::pair{"line_ending", &write_options::line_ending}};
}

} // namespace bq::format::ue_ini
