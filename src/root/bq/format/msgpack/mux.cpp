#include <bq/format/msgpack.hpp>
#include <bq/format/msgpack/detail/options_fieldset.hpp>
#include <bq/format/msgpack/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::msgpack {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::msgpack> const instance;
    return instance;
}

} // namespace bq::format::msgpack
