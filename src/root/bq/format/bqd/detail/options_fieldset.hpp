#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/bqd/options.hpp>
#include <bq/format/detail/options_fieldset.hpp>

#include <utility>

namespace bq::format::bqd {

constexpr auto fieldset_of(type_tag<read_options>) {
    return format::detail::limits_fieldset<read_options>();
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"max_alignment", &write_options::max_alignment},
                    std::pair{"max_run", &write_options::max_run}};
}

} // namespace bq::format::bqd
