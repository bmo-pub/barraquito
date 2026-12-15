#include <bq/format/bson.hpp>
#include <bq/format/bson/detail/options_fieldset.hpp>
#include <bq/format/bson/mux.hpp>
#include <bq/format/mux/adapter.hpp>

namespace bq::format::bson {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::bson> const instance;
    return instance;
}

} // namespace bq::format::bson
