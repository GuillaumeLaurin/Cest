// Not a test itself: tests/CMakeLists.txt runs this binary with --slowest
// and checks the list (see the "slowest_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

TEST_SUITE("slowest fixture") {
  cest::describe("timing", []() {
    cest::it("sleeps 300 ms", []() { std::this_thread::sleep_for(300ms); });
    cest::it("is fast", []() {});
    cest::it("sleeps 100 ms and fails", []() {
      std::this_thread::sleep_for(100ms);
      cest::expect(1).toBe(2);
    });
    cest::it.skip("is skipped", []() {});
  });
}
