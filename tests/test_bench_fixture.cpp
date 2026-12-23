// Not a test itself: tests/CMakeLists.txt runs this binary with and without
// --benchmark (see the "bench_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <cstdint>

TEST_SUITE("bench fixture") {
  cest::describe("benchmarks", []() {
    cest::it("measures", []() {
      cest::bench("sum 1000", [](cest::BenchState &state) {
        state.measure([] {
          std::uint64_t total = 0;
          for (std::uint64_t i = 0; i < 1000; ++i)
            total += i;
          return total;
        });
      });
    });
  });
}
