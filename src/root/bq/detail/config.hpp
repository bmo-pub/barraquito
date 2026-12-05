#pragma once

#if defined(_MSC_VER) && !defined(__clang__)
#define BQ_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define BQ_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

#if defined(_MSC_VER) && !defined(__clang__)
#define BQ_NOINLINE __declspec(noinline)
#else
#define BQ_NOINLINE [[gnu::noinline]]
#endif
