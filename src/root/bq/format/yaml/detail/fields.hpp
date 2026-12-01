#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/fields.hpp>
#include <bq/format/yaml/options.hpp>

#include <utility>

namespace bq::format::yaml {

constexpr auto field_table(type_tag<read_options>) {
    return format::detail::limit_fields<read_options>();
}

constexpr auto field_table(type_tag<write_options>) {
    return fieldset{};
}

} // namespace bq::format::yaml
