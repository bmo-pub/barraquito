#pragma once

// Include before any <boost/...> header.
#include <boost/version.hpp>

static_assert(BOOST_VERSION >= 108300, "Barraquito needs Boost 1.83 or newer");
