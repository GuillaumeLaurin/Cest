// Including Cest must not leak <windows.h> macros into user code.
//
// CommonConfig defines NOMINMAX and WIN32_LEAN_AND_MEAN for the whole
// self-test build; they are removed here so this file sees Cest the way a
// user project does. Most of the check happens at compile time.
#undef NOMINMAX
#undef WIN32_LEAN_AND_MEAN

// The standard library may define some of them itself (MinGW's libstdc++
// defines NOMINMAX): only what Cest adds on top is a leak.
#include <algorithm>
#include <limits>
#include <string>
#ifdef NOMINMAX
#define TEST_STD_DEFINES_NOMINMAX
#endif
#ifdef WIN32_LEAN_AND_MEAN
#define TEST_STD_DEFINES_WIN32_LEAN_AND_MEAN
#endif

#define CEST_MAIN
#include "cest/core.hpp"
#include "mocks.hpp"

#if defined(min) || defined(max)
#error "Cest leaked the min / max macros of <windows.h>"
#endif
#if defined(NOMINMAX) && !defined(TEST_STD_DEFINES_NOMINMAX)
#error "Cest leaked NOMINMAX"
#endif
#if defined(WIN32_LEAN_AND_MEAN) &&                                            \
    !defined(TEST_STD_DEFINES_WIN32_LEAN_AND_MEAN)
#error "Cest leaked WIN32_LEAN_AND_MEAN"
#endif

TEST_SUITE("windows.h hygiene") {
  cest::it("std::max and numeric_limits<T>::max() still compile", []() {
    cest::expect(std::max(1, 2)).toBe(2);
    cest::expect(std::numeric_limits<int>::max() > 0).toBe(true);
  });
}
