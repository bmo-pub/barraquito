#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/cbor/options.hpp>
#include <bq/format/detail/fields.hpp>

#include <utility>

namespace bq::format::cbor {

constexpr auto field_table(type_tag<read_options>) {
    return format::detail::limit_fields<read_options>();
}

constexpr auto field_table(type_tag<write_options>) {
    return fieldset{std::pair{"text_limit", &write_options::text_limit}};
}

} // namespace bq::format::cbor
