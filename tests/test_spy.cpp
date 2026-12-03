#define CEST_MAIN
#include "cest.hpp"

#include "cest/mocks/call_order.hpp"
#include "cest/mocks/mock.hpp"
#include "cest/mocks/spy.hpp"

#include <functional>
#include <string>

using namespace cest;

namespace {
int add(int a, int b) { return a + b; }

std::string messageOf(const std::function<void()> &body) {
  try {
    body();
  } catch (const AssertionError &e) {
    return e.what();
  }
  return std::string();
}

bool has(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}
} // namespace

TEST_SUITE("spy") {
  describe("input forms", [] {
    it("wraps a lambda", [] {
      auto real = [](int a, int b) { return a + b; };
      auto spied = spy(real);
      expect(spied(1, 2)).toBe(3);
      expect(spied).toHaveBeenCalledWith(1, 2);
      expect(spied.callCount()).toBe(std::size_t(1));
    });

    it("wraps a temporary lambda", [] {
      auto spied = spy([](int x) { return x * 2; });
      expect(spied(21)).toBe(42);
    });

    it("wraps a mutable lambda and keeps its state", [] {
      auto spied = spy([n = 0]() mutable { return ++n; });
      expect(spied()).toBe(1);
      expect(spied()).toBe(2);
    });

    it("wraps a std::function", [] {
      std::function<std::string(const std::string &)> fn =
          [](const std::string &s) { return s + "!"; };
      auto spied = spy(fn);
      expect(spied("hi")).toBe(std::string("hi!"));
      expect(spied.wasCalledWith("hi")).toBe(true);
    });

    it("wraps a function pointer", [] {
      auto spied = spy(&add);
      expect(spied(2, 3)).toBe(5);
      expect(spied).toHaveBeenCalledWith(2, 3);
    });

    it("wraps a function reference", [] {
      auto spied = spy(add);
      expect(spied(4, 5)).toBe(9);
      expect(spied.callCount()).toBe(std::size_t(1));
    });

    it("wraps a void callable", [] {
      int sum = 0;
      auto spied = spy([&sum](int x) { sum += x; });
      spied(3);
      spied(4);
      expect(sum).toBe(7);
      expect(spied).toHaveBeenCalledTimes(2);
    });
  });

  describe("MockFn API", [] {
    it("records every call", [] {
      auto spied = spy(&add);
      spied(1, 1);
      spied(2, 2);
      const auto calls = spied.calls();
      expect(calls.size()).toBe(std::size_t(2));
      expect(std::get<0>(calls[1])).toBe(2);
    });

    it("mockClear forgets calls but still forwards", [] {
      auto spied = spy(&add);
      spied(1, 1);
      spied.mockClear();
      expect(spied.wasCalled()).toBe(false);
      expect(spied(2, 2)).toBe(4);
    });

    it("mockImplementation overrides the original", [] {
      auto spied = spy(&add);
      spied.mockImplementation([](int, int) { return -1; });
      expect(spied(1, 1)).toBe(-1);
    });

    it("copies share the recorded calls", [] {
      auto spied = spy(&add);
      auto copy = spied;
      copy(1, 2);
      expect(spied.callCount()).toBe(std::size_t(1));
    });
  });
}

TEST_SUITE("CallOrder") {
  describe("toHaveCalledInOrder", [] {
    it("passes when calls happened in that order", [] {
      CallOrder order;
      MockFn<void(std::string)> sendEmail{order};
      MockFn<void(std::string)> logAudit{order};
      sendEmail("a");
      logAudit("b");
      expect(order).toHaveCalledInOrder(sendEmail, logAudit);
    });

    it("fails when the order is reversed", [] {
      CallOrder order;
      MockFn<void()> first{order, "first"};
      MockFn<void()> second{order, "second"};
      second();
      first();
      const std::string msg =
          messageOf([&] { expect(order).toHaveCalledInOrder(first, second); });
      expect(has(msg, "toHaveCalledInOrder(first, second)")).toBe(true);
      expect(has(msg, "recorded calls: second, first")).toBe(true);
      expect(has(msg, "stopped matching at: second")).toBe(true);
    });

    it("accepts a subsequence, not just contiguous calls", [] {
      CallOrder order;
      MockFn<void()> a{order}, b{order}, c{order};
      a();
      c();
      b();
      c();
      expect(order).toHaveCalledInOrder(a, b);
      expect(order).toHaveCalledInOrder(a, b, c);
      expect(order).toHaveCalledInOrder(c, b, c);
      expect(order).Not().toHaveCalledInOrder(b, a);
    });

    it("counts repeated calls of the same mock", [] {
      CallOrder order;
      MockFn<void()> a{order};
      a();
      expect(order).Not().toHaveCalledInOrder(a, a);
      a();
      expect(order).toHaveCalledInOrder(a, a);
    });

    it("fails when a listed mock was never called", [] {
      CallOrder order;
      MockFn<void()> a{order}, b{order};
      a();
      const std::string msg =
          messageOf([&] { expect(order).toHaveCalledInOrder(a, b); });
      expect(has(msg, "mock#2")).toBe(true);
    });

    it("works with value-returning mocks and spies", [] {
      CallOrder order;
      MockFn<int()> getId{order, "getId"};
      getId.mockReturnValue(7);
      auto doubled = spy(order, [](int x) { return x * 2; });
      expect(getId()).toBe(7);
      doubled(7);
      expect(order.size()).toBe(std::size_t(2));
    });

    it("ignores mocks that did not opt in", [] {
      CallOrder order;
      MockFn<void()> tracked{order};
      MockFn<void()> untracked;
      untracked();
      tracked();
      expect(order.size()).toBe(std::size_t(1));
    });

    it("keeps working after the CallOrder goes out of scope", [] {
      MockFn<void()> a;
      {
        CallOrder order;
        a = MockFn<void()>(order);
      }
      a();
    });

    it("clear() forgets the recorded sequence", [] {
      CallOrder order;
      MockFn<void()> a{order};
      a();
      order.clear();
      expect(order.size()).toBe(std::size_t(0));
      expect(order.describe()).toBe(std::string("no calls"));
    });
  });
}
