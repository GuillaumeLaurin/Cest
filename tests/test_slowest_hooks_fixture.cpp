// Not a test itself: tests/CMakeLists.txt runs this binary with --slowest
// and checks the list of the slowest beforeAll / afterAll hooks (see the
// "slowest_hooks_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

TEST_SUITE("slowest hooks fixture") {
  cest::describe("database", []() {
    cest::beforeAll([]() { std::this_thread::sleep_for(300ms); });
    cest::afterAll([]() { std::this_thread::sleep_for(50ms); });
    cest::it("queries", []() {});
  });

  cest::describe("cache", []() {
    cest::beforeAll([]() { std::this_thread::sleep_for(150ms); });
    cest::it("reads", []() {});
  });

  // No beforeAll / afterAll: not listed.
  cest::describe("plain", []() { cest::it("runs", []() {}); });
}
