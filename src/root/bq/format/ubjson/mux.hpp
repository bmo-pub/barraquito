#pragma once

namespace bq::format::mux {
class base;
} // namespace bq::format::mux

namespace bq::format::ubjson {

mux::base const& mux_base() noexcept;

} // namespace bq::format::ubjson
