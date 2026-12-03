// Fixture binary for the ordering tests (randomization and --failed-first).
//
// "beta.b1" fails when the environment variable CEST_ORDER_FAIL is set, which
// lets tests/CheckOrdering.cmake produce, then fix, a failure between two
// runs. See that script for the scenarios.
#define CEST_MAIN
#include "cest/core.hpp"

#include <cstdlib>

namespace {
// std::getenv is flagged as unsafe by MSVC (C4996).
bool envIsSet(const char *name) {
#ifdef _MSC_VER
  char *value = nullptr;
  std::size_t size = 0;
  const bool set = _dupenv_s(&value, &size, name) == 0 && value != nullptr;
  std::free(value);
  return set;
#else
  return std::getenv(name) != nullptr;
#endif
}
} // namespace

TEST_SUITE("order fixture") {
  cest::describe("alpha", []() {
    cest::it("a1", []() {});
    cest::it("a2", []() {});
    cest::it("a3", []() {});
  });

  cest::describe("beta", []() {
    cest::it("b1", []() {
      if (envIsSet("CEST_ORDER_FAIL"))
        cest::expect(1).toBe(2);
    });
    cest::it("b2", []() {});
  });

  cest::describe("gamma", []() { cest::it("g1", []() {}); });
}
