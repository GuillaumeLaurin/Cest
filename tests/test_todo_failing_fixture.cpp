// Not a test itself: tests/CMakeLists.txt runs this binary and checks how
// it.todo and it.failing are reported (see the "todo_" and "failing_"
// tests).
#define CEST_MAIN
#include <cest.hpp>

TEST_SUITE("todo and failing fixture") {
  cest::describe("planned", []() {
    cest::it.todo("handles leap years");
    cest::it("adds", []() { cest::expect(1 + 1).toBe(2); });
  });

  cest::describe.skip("skipped describe",
                      []() { cest::it.todo("still a todo"); });

  cest::describe("known bugs", []() {
    cest::it.failing("rounds half to even", []() { cest::expect(3).toBe(2); });
    cest::it.failing("softly", []() { cest::softExpect(1).toBe(2); });
  });

  cest::describe("fixed bugs", []() {
    cest::it.failing("now passes", []() { cest::expect(2).toBe(2); });
  });
}
