// Not a test itself: tests/CMakeLists.txt runs this binary and checks the
// names and reports of typed tests (see the "typed_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <deque>
#include <tuple>
#include <vector>

TEST_SUITE("typed fixture") {
  cest::describe("math", []() {
    cest::it.forTypes<int, long, double>("adds zero", []<typename T>() {
      cest::expect(T{1} + T{0}).toBe(T{1});
    });

    // Fails for the floating-point type only.
    cest::it.forTypes<std::tuple<int, float>>(
        "halves", []<typename T>() { cest::expect(T{3} / T{2}).toBe(T{1}); });
  });

  cest::describe.forTypes<std::vector<int>, std::deque<int>>(
      "container", []<typename C>() {
        cest::it("starts empty", []() { cest::expect(C{}.size()).toBe(0u); });
      });
}
