// A user file that includes <windows.h> itself, before Cest and without
// NOMINMAX, so the min / max macros are defined: Cest must still compile.
#undef NOMINMAX
#if defined(_WIN32)
#include <windows.h>
#endif

#include "cest/core.hpp"

TEST_SUITE("windows.h included first") {
  cest::it("compiles with the min / max macros defined",
           []() { cest::expect(1).toBe(1); });
}
