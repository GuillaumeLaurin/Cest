// Fixture binary for the ordering tests (randomization and --failed-first).
//
// "beta.b1" fails when the environment variable CEST_ORDER_FAIL is set, which
// lets tests/CheckOrdering.cmake produce, then fix, a failure between two
// runs. See that script for the scenarios.
#define CEST_MAIN
#include "cest/core.hpp"

#include <cstdlib>

TEST_SUITE("order fixture") {
  cest::describe("alpha", []() {
    cest::it("a1", []() {});
    cest::it("a2", []() {});
    cest::it("a3", []() {});
  });

  cest::describe("beta", []() {
    cest::it("b1", []() {
      if (std::getenv("CEST_ORDER_FAIL") != nullptr)
        cest::expect(1).toBe(2);
    });
    cest::it("b2", []() {});
  });

  cest::describe("gamma", []() { cest::it("g1", []() {}); });
}
