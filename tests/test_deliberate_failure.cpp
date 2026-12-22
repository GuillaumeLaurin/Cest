#include "cest/core.hpp"

using namespace cest;

// Deliberately failing test for issue #19: checks that the JUnit report is
// turned into an annotation on the pull request. Do not merge.
TEST_SUITE("junit annotation check") {
  describe("deliberate failure", [] {
    it("fails on purpose & shows <escaped> \"text\"",
       [] { expect(1).toBe(2); });
  });
}
