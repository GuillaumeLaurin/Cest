// Fixture binary: `it` and hooks written directly in a TEST_SUITE, outside
// any `describe`.
//
// They belong to their file: the tests are reported (and a failing one marks
// the file as failed), and the hooks only wrap the tests of this file.
// tests/CMakeLists.txt runs it through CheckExitCode.cmake.
#define CEST_MAIN
#include "cest/core.hpp"

/// Set by this file's root beforeEach, cleared by its root afterEach.
bool GRootHookActive = false;

TEST_SUITE("root level") {
  cest::beforeEach([]() { GRootHookActive = true; });
  cest::afterEach([]() { GRootHookActive = false; });

  cest::it("root passes", []() { cest::expect(GRootHookActive).toBe(true); });
  cest::it("root fails", []() { cest::expect(1).toBe(2); });

  cest::describe("nested", []() {
    cest::it("nested passes", []() { cest::expect(1).toBe(1); });
  });
}
