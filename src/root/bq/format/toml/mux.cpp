#include <bq/format/mux/adapter.hpp>
#include <bq/format/toml.hpp>
#include <bq/format/toml/detail/options_fieldset.hpp>
#include <bq/format/toml/mux.hpp>

namespace bq::format::toml {

mux::base const& mux_base() noexcept {
    static mux::adapter<bq::toml> const instance;
    return instance;
}

} // namespace bq::format::toml
