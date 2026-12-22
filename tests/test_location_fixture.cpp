// Fixture binary: the console reporter prints `at <file>:<line>` under the
// message of a failed assertion, in a test body and in a hook.
// tests/CMakeLists.txt runs it through CheckExitCode.cmake.
#define CEST_MAIN
#include "cest/core.hpp"

TEST_SUITE("failure locations") {
  cest::describe("test body", []() {
    cest::it("fails", []() { cest::expect(1).toBe(2); });
  });

  cest::describe("hook", []() {
    cest::beforeEach([]() { cest::expect(1).toBe(3); });
    cest::it("is wrapped by a failing beforeEach", []() {});
  });
}
