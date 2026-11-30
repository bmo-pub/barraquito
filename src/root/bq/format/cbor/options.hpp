#pragma once

#include <cstddef>

namespace bq::format::cbor {

struct read_options {
    std::size_t max_depth = 0;
    std::size_t max_entries = 0;
};

struct write_options {};

} // namespace bq::format::cbor
