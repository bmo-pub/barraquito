#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/detail/options_fieldset.hpp>
#include <bq/format/ubjson/options.hpp>

#include <array>
#include <utility>

namespace bq::format::ubjson {

constexpr std::array<format::detail::enumerator_text<ubjson::optimization>, 2>
enumerators(type_tag<ubjson::optimization>) {
    return {{{"count", ubjson::optimization::count}, {"none", ubjson::optimization::none}}};
}

using format::detail::decode_tree;

constexpr auto fieldset_of(type_tag<read_options>) {
    return format::detail::limits_fieldset<read_options>();
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"optimization", &write_options::optimization},
                    std::pair{"text_limit", &write_options::text_limit}};
}

} // namespace bq::format::ubjson
