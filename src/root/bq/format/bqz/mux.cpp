#include <bq/format/bqz.hpp>
#include <bq/format/bqz/detail/options_fieldset.hpp>
#include <bq/format/bqz/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::bqz {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::bqz> const instance;
    return instance;
}

} // namespace bq::format::bqz
