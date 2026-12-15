#pragma once

#include <bq/detail/boost_prologue.hpp>
#include <bq/detail/config.hpp>

// A program built against other Boost headers than the library fails to link with the name
// bq_boost_<its BOOST_VERSION>.
#define BQ_BOOST_PASTE(prefix, version) prefix##version
#define BQ_BOOST_EXPAND(prefix, version) BQ_BOOST_PASTE(prefix, version)
#define BQ_BOOST_SYMBOL BQ_BOOST_EXPAND(bq_boost_, BOOST_VERSION)

extern "C" BQ_PUBLIC_API void BQ_BOOST_SYMBOL();

#if defined(_MSC_VER)
#define BQ_BOOST_STRING(symbol) BQ_BOOST_STRING_EXPANDED(symbol)
#define BQ_BOOST_STRING_EXPANDED(symbol) #symbol
#if defined(_M_IX86)
#pragma comment(linker, "/include:_" BQ_BOOST_STRING(BQ_BOOST_SYMBOL))
#else
#pragma comment(linker, "/include:" BQ_BOOST_STRING(BQ_BOOST_SYMBOL))
#endif
#else
namespace bq::detail {
[[gnu::used]] static void (*const boost_abi_pin_reference)() = &BQ_BOOST_SYMBOL;
}
#endif
