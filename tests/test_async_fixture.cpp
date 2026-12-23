// Not a test itself: tests/CMakeLists.txt runs this binary and checks how
// failing and timed-out cest::Done tests are reported (see the "async_"
// tests).
#define CEST_MAIN
#include <cest.hpp>

#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>

using namespace std::chrono_literals;

TEST_SUITE("async fixture") {
  cest::describe("done", []() {
    cest::it("passes",
             [](cest::Done done) { std::thread([done] { done(); }).detach(); });

    cest::it("fails on another thread", [](cest::Done done) {
      std::thread([done] {
        cest::expect(2 + 2).toBe(5);
        done();
      }).detach();
    });

    cest::it("fails with done(error)", [](cest::Done done) {
      std::thread([done] { done("connection refused"); }).detach();
    });

    cest::it("fails with an exception", [](cest::Done done) {
      std::thread([done] {
        done(std::make_exception_ptr(std::runtime_error("bad reply")));
      }).detach();
    });
  });

  cest::describe("never", []() {
    cest::it("times out", [](cest::Done) {}, {.Timeout = 300ms});

    cest::it("waits the default time", [](cest::Done) {});
  });
}
