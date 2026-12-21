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

// SCons defines BQ_SHARED_BUILD when it builds the shared library; users of the shared library
// define BQ_SHARED_LINK.
#if defined(BQ_SHARED_BUILD) && defined(BQ_SHARED_LINK)
#error "define BQ_SHARED_BUILD or BQ_SHARED_LINK, not both"
#endif

#if defined(_WIN32)
#if defined(BQ_SHARED_BUILD)
#define BQ_PUBLIC_API __declspec(dllexport)
#elif defined(BQ_SHARED_LINK)
#define BQ_PUBLIC_API __declspec(dllimport)
#else
#define BQ_PUBLIC_API
#endif
#elif defined(BQ_SHARED_BUILD) || defined(BQ_SHARED_LINK)
#define BQ_PUBLIC_API __attribute__((visibility("default")))
#else
#define BQ_PUBLIC_API
#endif

// A class template that users can also instantiate, such as
// `format::detail::described_category`. On Windows, dllimport on the template breaks the
// instantiations of users, so it marks nothing there.
#if !defined(_WIN32) && (defined(BQ_SHARED_BUILD) || defined(BQ_SHARED_LINK))
#define BQ_PUBLIC_TEMPLATE __attribute__((visibility("default")))
#else
#define BQ_PUBLIC_TEMPLATE
#endif
