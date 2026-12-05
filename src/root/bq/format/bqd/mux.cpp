#include <bq/format/bqd.hpp>
#include <bq/format/bqd/detail/fields.hpp>
#include <bq/format/bqd/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::bqd {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::bqd> const instance;
    return instance;
}

} // namespace bq::format::bqd
