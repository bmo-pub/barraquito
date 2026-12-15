#include <bq/format/mux/adapter.hpp>
#include <bq/format/yaml.hpp>
#include <bq/format/yaml/detail/options_fieldset.hpp>
#include <bq/format/yaml/mux.hpp>

namespace bq::format::yaml {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::yaml> const instance;
    return instance;
}

} // namespace bq::format::yaml
