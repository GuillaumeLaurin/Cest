// toHaveBeenLastCalledWith and toHaveBeenNthCalledWith, with literal
// arguments, argument matchers, .Not(), spies, and too few calls.
#include "cest/core.hpp"
#include "cest/mocks/mock.hpp"
#include "cest/mocks/spy.hpp"

#include <string>

namespace {

std::string messageOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return "<no failure>";
}

bool has(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_SUITE("last and nth call") {
  cest::describe("toHaveBeenLastCalledWith", []() {
    cest::it("checks the last call only", []() {
      cest::MockFn<void(std::string)> save;
      save("draft-1");
      save("draft-2");
      save("draft-3");
      cest::expect(save).toHaveBeenLastCalledWith("draft-3");
      cest::expect(save).Not().toHaveBeenLastCalledWith("draft-1");
    });

    cest::it("accepts argument matchers", []() {
      cest::MockFn<void(std::string, int)> log;
      log("a", 1);
      log("b", 2);
      cest::expect(log).toHaveBeenLastCalledWith(cest::anything(), 2);
      cest::expect(log).Not().toHaveBeenLastCalledWith(
          cest::any<std::string>(),
          cest::that<int>([](int n) { return n < 2; }));
    });

    cest::it("fails on a mock that was never called", []() {
      cest::MockFn<void(int)> mock;
      cest::expect(mock).Not().toHaveBeenLastCalledWith(1);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenLastCalledWith(1); });
      cest::expect(has(msg, "toHaveBeenLastCalledWith(1)\n  received: no "
                            "calls"))
          .toBe(true);
    });

    cest::it("prints the last call in its message", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      mock(2);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenLastCalledWith(1); });
      cest::expect(has(msg, "received: last call (2) of 2")).toBe(true);
    });
  });

  cest::describe("toHaveBeenNthCalledWith", []() {
    cest::it("counts calls from 1", []() {
      cest::MockFn<void(std::string)> save;
      save("draft-1");
      save("draft-2");
      cest::expect(save).toHaveBeenNthCalledWith(1, "draft-1");
      cest::expect(save).toHaveBeenNthCalledWith(2, "draft-2");
      cest::expect(save).Not().toHaveBeenNthCalledWith(1, "draft-2");
    });

    cest::it("accepts argument matchers", []() {
      cest::MockFn<void(int, int)> mock;
      mock(1, 10);
      mock(2, 20);
      cest::expect(mock).toHaveBeenNthCalledWith(
          2, cest::anything(), cest::that<int>([](int v) { return v > 15; }));
      cest::expect(mock).Not().toHaveBeenNthCalledWith(1, cest::anything(), 20);
    });

    cest::it("fails with the call count when there are too few calls", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      cest::expect(mock).Not().toHaveBeenNthCalledWith(3, 1);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenNthCalledWith(3, 1); });
      cest::expect(has(msg, "toHaveBeenNthCalledWith(3, 1)\n  "
                            "received: only 1 call(s)"))
          .toBe(true);
    });

    cest::it("prints the nth call in its message", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      mock(2);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenNthCalledWith(1, 2); });
      cest::expect(has(msg, "received: call 1 (1) of 2")).toBe(true);
    });

    cest::it("rejects n = 0", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenNthCalledWith(0, 1); });
      cest::expect(has(msg, "n counts from 1")).toBe(true);
      const auto negated = messageOf(
          [&] { cest::expect(mock).Not().toHaveBeenNthCalledWith(0, 1); });
      cest::expect(has(negated, "n counts from 1")).toBe(true);
    });
  });

  cest::describe("spy()", []() {
    cest::it("supports both matchers", []() {
      auto add = cest::spy([](int a, int b) { return a + b; });
      add(1, 2);
      add(3, 4);
      cest::expect(add).toHaveBeenNthCalledWith(1, 1, 2);
      cest::expect(add).toHaveBeenLastCalledWith(3, cest::anything());
      cest::expect(add).Not().toHaveBeenLastCalledWith(1, 2);
    });
  });

  cest::describe("a mock without arguments", []() {
    cest::it("supports both matchers", []() {
      cest::MockFn<int()> tick;
      tick();
      cest::expect(tick).toHaveBeenLastCalledWith();
      cest::expect(tick).toHaveBeenNthCalledWith(1);
      cest::expect(tick).Not().toHaveBeenNthCalledWith(2);
      const auto msg =
          messageOf([&] { cest::expect(tick).toHaveBeenNthCalledWith(2); });
      cest::expect(has(msg, "toHaveBeenNthCalledWith(2)\n")).toBe(true);
      cest::expect(cest::detail::printArguments(std::tuple<>()))
          .toBe(std::string("()"));
    });
  });
}
