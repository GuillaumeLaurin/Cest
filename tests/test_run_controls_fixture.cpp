// Not a test itself: tests/CMakeLists.txt runs this binary with --bail,
// --repeat and --retries and checks the result (see the "controls_"
// tests). The counters live in the process: an --isolate or -j child
// retries within itself.
#define CEST_MAIN
#include <cest.hpp>

namespace {

int GFlakyRuns = 0;
int GStubbornRuns = 0;

} // namespace

TEST_SUITE("run controls fixture") {
  cest::describe("controls", []() {
    cest::it("passes first", []() { cest::expect(1).toBe(1); });
    cest::it("fails first", []() { cest::expect(1).toBe(2); });
    cest::it("fails second", []() { cest::expect(3).toBe(4); });
    cest::it("passes last", []() { cest::expect(5).toBe(5); });
  });

  cest::describe("flaky", []() {
    cest::it("passes on its second run",
             []() { cest::expect(++GFlakyRuns).toBeGreaterThan(1); },
             {.Retries = 2});

    cest::it("passes on its third run",
             []() { cest::expect(++GStubbornRuns).toBeGreaterThan(2); });
  });
}
