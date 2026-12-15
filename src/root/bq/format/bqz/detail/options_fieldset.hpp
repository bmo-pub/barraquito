#pragma once

#include <bq/codec/fieldset.hpp>
#include <bq/format/bqz/options.hpp>

#include <utility>

namespace bq::format::bqz {

constexpr auto fieldset_of(type_tag<read_options>) {
    return fieldset{std::pair{"max_depth", &read_options::max_depth},
                    std::pair{"max_entries", &read_options::max_entries},
                    std::pair{"max_size", &read_options::max_size},
                    std::pair{"threads", &read_options::threads}};
}

constexpr auto fieldset_of(type_tag<write_options>) {
    return fieldset{std::pair{"max_alignment", &write_options::max_alignment},
                    std::pair{"max_run", &write_options::max_run},
                    std::pair{"acceleration", &write_options::acceleration},
                    std::pair{"block_size", &write_options::block_size},
                    std::pair{"threads", &write_options::threads},
                    std::pair{"content_checksum", &write_options::content_checksum}};
}

} // namespace bq::format::bqz
