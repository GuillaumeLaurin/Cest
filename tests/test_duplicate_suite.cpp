#define CEST_MAIN
#include "cest.hpp"

// Reusing a name inside one file merges the suites; the runner warns about it
// on stderr before the run starts (checked by the ctest
// PASS_REGULAR_EXPRESSION).
TEST_SUITE("twice") {
  cest::it("first", [] { cest::expect(1).toBe(1); });
}

TEST_SUITE("twice") {
  cest::it("second", [] { cest::expect(2).toBe(2); });
}

TEST_SUITE("once") {
  cest::it("third", [] { cest::expect(3).toBe(3); });
}
