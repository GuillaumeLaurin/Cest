// Future matchers (resolvesTo, resolvesToSatisfy, resolves, rejectsWith)
// and cest::Done tests that pass. Failing and timed-out Done tests are
// checked by test_async_fixture.cpp.
#include "cest/core.hpp"

#include <future>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

std::string failureOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return "<no failure>";
}

std::future<int> ready(int value) {
  std::promise<int> p;
  p.set_value(value);
  return p.get_future();
}

std::future<int> failed() {
  std::promise<int> p;
  p.set_exception(std::make_exception_ptr(std::runtime_error("boom")));
  return p.get_future();
}

} // namespace

TEST_SUITE("async") {
  cest::describe("future matchers", []() {
    cest::it("resolvesTo checks the value", []() {
      cest::expect(std::async(std::launch::async, [] {
        return 42;
      })).resolvesTo(42);
      cest::expect(ready(1)).Not().resolvesTo(2);
      cest::expect(failureOf([] {
        cest::expect(ready(1)).resolvesTo(2);
      })).toBe(std::string("expect(future).resolvesTo(2)\n  resolved to 1"));
    });

    cest::it("resolvesTo fails on an exception", []() {
      cest::expect(failureOf([] {
        cest::expect(failed()).resolvesTo(2);
      })).toBe(std::string("expect(future).resolvesTo(2)\n  it threw: boom"));
    });

    cest::it("resolvesToSatisfy takes a predicate", []() {
      cest::expect(ready(8)).resolvesToSatisfy(
          [](int v) { return v % 2 == 0; });
      cest::expect(ready(7)).Not().resolvesToSatisfy(
          [](int v) { return v % 2 == 0; });
    });

    cest::it("resolves accepts any value, and std::future<void>", []() {
      cest::expect(ready(3)).resolves();
      cest::expect(std::async(std::launch::async, [] {})).resolves();
      cest::expect(failed()).Not().resolves();
    });

    cest::it("rejectsWith checks the exception type", []() {
      cest::expect(failed()).rejectsWith<std::runtime_error>();
      cest::expect(failed()).rejectsWith<std::exception>();
      cest::expect(ready(1)).Not().rejectsWith<std::runtime_error>();
      cest::expect(failureOf([] {
        cest::expect(ready(1)).rejectsWith<std::runtime_error>();
      }))
          .toBe(std::string("expect(future).rejectsWith(std::runtime_error)\n"
                            "  it resolved"));
      cest::expect(failureOf([] {
        cest::expect(failed()).rejectsWith<std::logic_error>();
      }))
          .toBe(std::string("expect(future).rejectsWith(std::logic_error)\n"
                            "  it threw another exception: boom"));
    });

    cest::it("works on a std::shared_future", []() {
      const std::shared_future<int> shared = ready(5).share();
      cest::expect(shared).resolvesTo(5);
      cest::expect(shared).resolvesTo(5); // A shared future can be read twice.
    });

    cest::it("fails on a future without a shared state", []() {
      cest::expect(
          failureOf([] { cest::expect(std::future<int>()).resolves(); }))
          .toBe(std::string("expect(future).resolves()\n"
                            "  the future has no shared state"));
    });
  });

  cest::describe("cest::Done", []() {
    cest::it("ends when done() is called on another thread",
             [](cest::Done done) {
               std::thread([done] {
                 std::this_thread::sleep_for(std::chrono::milliseconds(20));
                 cest::expect(1).toBe(1);
                 done();
               }).detach();
             });

    cest::it("can be called on the test's own thread",
             [](cest::Done done) { done(); });

    cest::it("accepts a null exception_ptr as success",
             [](cest::Done done) { done(std::exception_ptr()); });

    cest::it("takes the options of it", [](cest::Done done) { done(); },
             {.Timeout = std::chrono::milliseconds(2000)});
  });
}
