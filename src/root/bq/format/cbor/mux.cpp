#include <bq/format/cbor.hpp>
#include <bq/format/cbor/detail/options_fieldset.hpp>
#include <bq/format/cbor/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::cbor {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::cbor> const instance;
    return instance;
}

} // namespace bq::format::cbor
