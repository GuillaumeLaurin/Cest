// Not a test itself: tests/CMakeLists.txt runs this binary and checks how
// soft failures are reported (see the "soft_" tests).
#define CEST_MAIN
#include <cest.hpp>

TEST_SUITE("soft fixture") {
  cest::describe("soft", []() {
    cest::it("passes", []() { cest::softExpect(1).toBe(1); });

    cest::it("fails three times", []() {
      cest::softExpect(1).toBe(2);
      cest::soft([] {
        cest::expect(3).toBe(4);
        cest::expect(5).toBe(6);
      });
    });

    cest::it("fails once", []() { cest::softExpect(7).toBe(8); });

    cest::it("ends with a hard failure", []() {
      cest::softExpect(9).toBe(10);
      cest::expect(11).toBe(12);
      cest::softExpect(13).toBe(14); // never reached
    });
  });
}
