#pragma once

#include <bq/detail/config.hpp>

namespace bq::format::mux {
class base;
} // namespace bq::format::mux

namespace bq::format::toml {

BQ_PUBLIC_API mux::base const& mux_base() noexcept;

} // namespace bq::format::toml
