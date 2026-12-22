// Not a test itself: tests/CMakeLists.txt runs this binary and checks how
// context messages are reported (see the "info_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <stdexcept>
#include <vector>

TEST_SUITE("info fixture") {
  cest::describe("info", []() {
    cest::it("names the failing iteration", []() {
      const std::vector<int> values{1, 2, -3, 4};
      for (std::size_t i = 0; i < values.size(); ++i) {
        cest::Info context("index ", i);
        CEST_CAPTURE(values[i]);
        cest::expect(values[i] > 0).toBe(true);
      }
    });

    cest::it("keeps the context of an exception", []() {
      cest::Info context("loading config.json");
      throw std::runtime_error("file not found");
    });
  });
}
