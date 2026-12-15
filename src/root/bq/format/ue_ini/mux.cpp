#include <bq/format/mux/adapter.hpp>
#include <bq/format/ue_ini.hpp>
#include <bq/format/ue_ini/detail/options_fieldset.hpp>
#include <bq/format/ue_ini/mux.hpp>

namespace bq::format::ue_ini {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::ue_ini> const instance;
    return instance;
}

} // namespace bq::format::ue_ini
