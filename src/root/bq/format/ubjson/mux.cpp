#include <bq/format/mux/adapter.hpp>
#include <bq/format/ubjson.hpp>
#include <bq/format/ubjson/detail/options_fieldset.hpp>
#include <bq/format/ubjson/mux.hpp>

namespace bq::format::ubjson {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::ubjson> const instance;
    return instance;
}

} // namespace bq::format::ubjson
