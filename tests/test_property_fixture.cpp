// Not a test itself: tests/CMakeLists.txt runs this binary with --seed and
// --property-cases, in process, with --isolate and with -j (see the
// "property_" tests).
#define CEST_MAIN
#include <cest.hpp>

TEST_SUITE("property fixture") {
  cest::it("counts cases", []() {
    int calls = 0;
    cest::forAll([&calls](int) { ++calls; });
    cest::expect(calls).toBe(7);
  });

  cest::it("fails", []() {
    cest::forAll([](int x) { cest::expect(x).toBeLessThan(50); });
  });
}
