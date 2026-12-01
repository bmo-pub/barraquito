#pragma once

namespace bq::format::mux {
class base;
} // namespace bq::format::mux

namespace bq::format::json {

mux::base const& mux_base() noexcept;

} // namespace bq::format::json
