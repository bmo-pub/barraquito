#include <bq/format/json.hpp>
#include <bq/format/json/detail/options_fieldset.hpp>
#include <bq/format/json/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::json {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::json> const instance;
    return instance;
}

} // namespace bq::format::json
