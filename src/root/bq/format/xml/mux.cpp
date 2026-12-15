#include <bq/format/mux/adapter.hpp>
#include <bq/format/xml.hpp>
#include <bq/format/xml/detail/options_fieldset.hpp>
#include <bq/format/xml/mux.hpp>

namespace bq::format::xml {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::xml> const instance;
    return instance;
}

} // namespace bq::format::xml
