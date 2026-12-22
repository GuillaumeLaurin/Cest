// Fixture binary: a failing it.each row is reported under its own name and
// the other rows still run; two rows with one name are warned about.
// tests/CMakeLists.txt runs it through CheckExitCode.cmake.
#define CEST_MAIN
#include "cest/core.hpp"

TEST_SUITE("it.each fixture") {
  cest::describe("rows", []() {
    cest::it.each<int>({1, 2, 3})("{0} is odd",
                                  [](int n) { cest::expect(n % 2).toBe(1); });
  });

  cest::describe("same name", []() {
    cest::it.each<int>({1, 2})("always the same", [](int) {});
  });
}
