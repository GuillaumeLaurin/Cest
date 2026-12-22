#ifndef CEST_UTILS_WINDOWS_HPP
#define CEST_UTILS_WINDOWS_HPP
// -*- C++ -*- Header-only

/**
 * @file include/cest/utils/windows.hpp
 * Includes <windows.h> without leaking its macros into the user's code.
 *
 * Cest only needs a handful of Win32 functions. Including <windows.h> as is
 * would define the `min` / `max` macros (breaking `std::min`, `std::max` and
 * `std::numeric_limits<T>::max()` in every file that includes Cest) and pull
 * in most of the Windows SDK. `WIN32_LEAN_AND_MEAN` and `NOMINMAX` are set
 * only for this include, and removed afterwards unless the user had already
 * defined them.
 */

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#define CEST_UNDEF_WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#define CEST_UNDEF_NOMINMAX
#endif

#include <windows.h>

#ifdef CEST_UNDEF_WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#undef CEST_UNDEF_WIN32_LEAN_AND_MEAN
#endif

#ifdef CEST_UNDEF_NOMINMAX
#undef NOMINMAX
#undef CEST_UNDEF_NOMINMAX
#endif

#endif // defined(_WIN32)

#endif // CEST_UTILS_WINDOWS_HPP
