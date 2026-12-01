#pragma once

#include <ios>
#include <istream>

namespace bq::format::detail {

// ADR 0050: an exception from the `streambuf` sets `badbit` and is rethrown if `exceptions()` has
// `badbit`.
inline void set_badbit(std::istream& input) {
    if (input.exceptions() & std::ios_base::badbit) {
        try {
            input.setstate(std::ios_base::badbit);
        } catch (std::ios_base::failure const&) {
        }
        throw;
    }
    input.setstate(std::ios_base::badbit);
}

} // namespace bq::format::detail
