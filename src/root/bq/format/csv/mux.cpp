#include <bq/format/csv.hpp>
#include <bq/format/csv/detail/options_fieldset.hpp>
#include <bq/format/csv/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::csv {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::csv> const instance;
    return instance;
}

} // namespace bq::format::csv
