// Fixture binary for the command-line tests.
//
// Its suites are chosen so that every exit code can be reached with a
// --filter: "pass" -> 0, "fail" -> 1, "hook" -> 3, no match -> 2.
// tests/CMakeLists.txt runs it through CheckExitCode.cmake. Running it
// without a filter exercises focus mode (only "focused" runs).
#define CEST_MAIN
#include "cest/core.hpp"

#include <stdexcept>

TEST_SUITE("runner command line fixture") {
  cest::describe("pass", []() {
    cest::it("first", []() { cest::expect(1).toBe(1); });
    cest::it("second", []() { cest::expect(2).toBe(2); });
    cest::it.skip("skipped", []() {});
  });

  cest::describe(
      "fail", []() { cest::it("breaks", []() { cest::expect(1).toBe(2); }); });

  cest::describe("hook", []() {
    cest::afterAll([]() { throw std::runtime_error("cleanup failed"); });
    cest::it("is fine", []() {});
  });

  // A name made of the characters a --filter regex would need escaped, for
  // --exact.
  cest::describe("special", []() {
    cest::it("odd name (1) [x].y", []() { cest::expect(1).toBe(1); });
  });

  cest::describe("focus", []() {
    cest::it.only("focused", []() {});
    cest::it("not focused", []() {});
  });
}
