// Not a test itself: tests/CMakeLists.txt runs this binary with the
// github, json and tap reporters (see the "report_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <cstdlib>

TEST_SUITE("reporters fixture") {
  cest::describe("report", []() {
    cest::it("passes", []() { cest::expect(1).toBe(1); });
    cest::it("fails", []() { cest::expect(1).toBe(2); });
    cest::it.skip("is skipped", []() {});
    cest::it.todo("is planned");
  });

  cest::describe("crash", []() { cest::it("aborts", []() { std::abort(); }); });
}
