// Not a test itself: tests/CMakeLists.txt runs this binary with --filter,
// --timeout and --isolate and checks how timeouts are reported (see the
// "timeout_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

namespace {

[[noreturn]] void hang() {
  for (;;)
    std::this_thread::sleep_for(10ms);
}

} // namespace

TEST_SUITE("timeout fixture") {
  cest::describe("fast", []() {
    cest::it("passes", []() { cest::expect(1).toBe(1); }, {.Timeout = 5000ms});
  });

  cest::describe(
      "own", []() { cest::it("hangs", []() { hang(); }, {.Timeout = 200ms}); });

  cest::describe("suite default", []() {
    cest::setTimeout(100ms);
    cest::it("hangs", []() { hang(); });
  });

  cest::describe("specific", []() {
    cest::setTimeout(50ms);
    cest::it("wins over its describe",
             []() { std::this_thread::sleep_for(150ms); }, {.Timeout = 5000ms});
  });

  cest::describe("plain", []() {
    cest::it("sleeps", []() { std::this_thread::sleep_for(300ms); });
  });
}
