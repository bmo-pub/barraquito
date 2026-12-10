#pragma once

#include <bq/detail/config.hpp>

#include <boost/version.hpp>

static_assert(BOOST_VERSION >= 108300, "Barraquito needs Boost 1.83 or newer");

#define BQ_BOOST_PASTE(prefix, version) prefix##version
#define BQ_BOOST_EXPAND(prefix, version) BQ_BOOST_PASTE(prefix, version)
#define BQ_BOOST_SYMBOL BQ_BOOST_EXPAND(bq_boost_, BOOST_VERSION)

// Defined in bq/boost_version.cpp with the Boost headers the library was built with.
extern "C" BQ_PUBLIC_API void BQ_BOOST_SYMBOL();
