#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/msgpack/options.hpp>

#include <utility>

namespace bq::format::msgpack {

constexpr auto fieldset_of(type_tag<read_options>) {
    return format::detail::limits_fieldset<read_options>();
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"text_limit", &write_options::text_limit}};
}

} // namespace bq::format::msgpack
