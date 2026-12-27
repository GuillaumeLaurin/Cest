// MockFn: once implementations, throwing, the arguments given to the
// implementation, recorded results, the return matchers and strict mocks.
#include <cest.hpp>
#include <mocks.hpp>

#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace {

std::string failureOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return "<no failure>";
}

struct Shape {
  Shape() = default;
  Shape(const Shape &) = default;
  virtual ~Shape() = default;
  virtual int sides() const { return 0; }
};

struct Square : Shape {
  int sides() const override { return 4; }
};

// Counts the copies made of the original.
struct Counted {
  Counted() = default;
  Counted(const Counted &other) : Copies(other.Copies + 1) {}
  Counted(Counted &&other) noexcept : Copies(other.Copies) {}
  int Copies = 0;
};

} // namespace

TEST_SUITE("MockFn: returns") {
  cest::describe("edge cases", []() {
    cest::it("go back to R{} when the implementation is cleared", []() {
      cest::MockFn<int()> fn;
      fn.mockImplementation([] { return 4; });
      cest::expect(fn()).toBe(4);
      fn.mockImplementation(nullptr);
      cest::expect(fn()).toBe(0);
    });

    cest::it("describe a pending result while the call runs", []() {
      cest::MockFn<int()> fn;
      std::string during;
      fn.mockImplementation([&fn, &during] {
        during = failureOf([&fn] { cest::expect(fn).toHaveReturnedTimes(5); });
        return 1;
      });
      fn();
      cest::expect(during.find("pending") != std::string::npos).toBe(true);
    });

    cest::it("fail a negated last-returned check that holds", []() {
      cest::MockFn<int()> fn;
      fn.mockReturnValue(3);
      fn();
      cest::expect(fn).Not().toHaveLastReturnedWith(4);
      const std::string message = failureOf(
          [&fn] { cest::expect(fn).Not().toHaveLastReturnedWith(3); });
      cest::expect(message.find(".not.toHaveLastReturnedWith(3)") !=
                   std::string::npos)
          .toBe(true);
    });

    cest::it("describe void results as returned", []() {
      cest::MockFn<void()> fn;
      fn();
      const std::string message =
          failureOf([&fn] { cest::expect(fn).toHaveReturnedTimes(2); });
      cest::expect(message.find("returned") != std::string::npos).toBe(true);
    });

    cest::it("fail a negated call order that matches", []() {
      cest::CallOrder order;
      cest::MockFn<void()> a{order, "a"};
      cest::MockFn<void()> b{order, "b"};
      a();
      b();
      const std::string message = failureOf(
          [&] { cest::expect(order).Not().toHaveCalledInOrder(a, b); });
      cest::expect(
          message.find("expect(callOrder).not.toHaveCalledInOrder(a, b)") !=
          std::string::npos)
          .toBe(true);
      cest::expect(message.find("stopped matching") == std::string::npos)
          .toBe(true);
    });
  });

  cest::describe("once implementations", []() {
    cest::it("are used in order, before the implementation", []() {
      cest::MockFn<int(int)> fn;
      fn.mockImplementation([](int x) { return x; })
          .mockImplementationOnce([](int x) { return x * 2; })
          .mockReturnValueOnce(100)
          .mockImplementationOnce([](int x) { return x * 3; });
      cest::expect(fn(5)).toBe(10);
      cest::expect(fn(5)).toBe(100);
      cest::expect(fn(5)).toBe(15);
      cest::expect(fn(5)).toBe(5);
    });

    cest::it("fall back to R{} when nothing else is set", []() {
      cest::MockFn<int()> fn;
      fn.mockReturnValueOnce(1);
      cest::expect(fn()).toBe(1);
      cest::expect(fn()).toBe(0);
    });

    cest::it("work on a void mock", []() {
      int seen = 0;
      cest::MockFn<void(int)> fn;
      fn.mockImplementationOnce([&seen](int x) { seen = x; });
      fn(7);
      fn(8);
      cest::expect(seen).toBe(7);
    });

    cest::it("are dropped by mockReset", []() {
      cest::MockFn<int()> fn;
      fn.mockReturnValueOnce(1).mockReturnValue(2);
      fn.mockReset();
      cest::expect(fn()).toBe(0);
    });

    cest::it("mockReturnValue replaces the implementation, as in Jest", []() {
      cest::MockFn<int()> fn;
      fn.mockImplementation([] { return 1; }).mockReturnValue(2);
      cest::expect(fn()).toBe(2);
      fn.mockImplementation([] { return 3; });
      cest::expect(fn()).toBe(3);
    });

    cest::it("keep the state of a mutable implementation", []() {
      cest::MockFn<int()> fn;
      fn.mockImplementation([n = 0]() mutable { return ++n; });
      fn();
      cest::expect(fn()).toBe(2);
    });

    cest::it("can return a type that cannot be copied", []() {
      cest::MockFn<std::unique_ptr<int>()> fn;
      fn.mockImplementationOnce([] { return std::make_unique<int>(4); });
      cest::expect(*fn()).toBe(4);
      cest::expect(fn() == nullptr).toBe(true);
      cest::expect(fn).toHaveReturnedTimes(2);
    });
  });

  cest::describe("mockThrow", []() {
    cest::it("throws on every call", []() {
      cest::MockFn<int(int)> fn;
      fn.mockThrow(std::runtime_error("down"));
      cest::expect(cest::Void([&] { fn(1); })).toThrowMessage("down");
      cest::expect(cest::Void([&] { fn(2); })).toThrowMessage("down");
      cest::expect(fn).toHaveBeenCalledTimes(2);
    });

    cest::it("mockThrowOnce throws on the next call only", []() {
      cest::MockFn<int()> fn;
      fn.mockReturnValue(3).mockThrowOnce(std::logic_error("once"));
      cest::expect(cest::Void([&] { fn(); })).toThrowMessage("once");
      cest::expect(fn()).toBe(3);
    });

    cest::it("works on a void mock", []() {
      cest::MockFn<void()> fn;
      fn.mockThrowOnce(std::runtime_error("a"))
          .mockThrow(std::runtime_error("b"));
      cest::expect(cest::Void([&] { fn(); })).toThrowMessage("a");
      cest::expect(cest::Void([&] { fn(); })).toThrowMessage("b");
      cest::expect(fn).Not().toHaveReturned();
    });
  });

  cest::describe("arguments of the implementation", []() {
    cest::it("keep the type of a derived object", []() {
      cest::MockFn<int(const Shape &)> fn;
      fn.mockImplementation([](const Shape &s) { return s.sides(); });
      cest::expect(fn(Square{})).toBe(4);
      fn.mockImplementationOnce([](const Shape &s) { return -s.sides(); });
      cest::expect(fn(Square{})).toBe(-4);
    });

    cest::it("keep it on a void mock", []() {
      cest::MockFn<void(const Shape &)> fn;
      int sides = 0;
      fn.mockImplementation([&sides](const Shape &s) { sides = s.sides(); });
      fn(Square{});
      cest::expect(sides).toBe(4);
    });

    cest::it("can be changed through a reference", []() {
      cest::MockFn<void(int &)> fn;
      int value = 1;
      fn(value); // Nothing is configured: the value is only recorded.
      cest::expect(value).toBe(1);
      fn.mockImplementation([](int &n) { n += 10; });
      fn(value);
      cest::expect(value).toBe(11);
      fn(value);
      cest::expect(value).toBe(21);
      // The recorded values are those of the calls, not the changed ones.
      cest::expect(fn).toHaveBeenLastCalledWith(11);
      cest::expect(fn).Not().toHaveBeenCalledWith(21);
    });

    cest::it("can be returned by reference", []() {
      cest::MockFn<int &(int &)> fn;
      fn.mockImplementation([](int &n) -> int & { return n; });
      int value = 1;
      cest::expect(&fn(value) == &value).toBe(true);
    });

    cest::it("can be moved from, and stay recorded", []() {
      cest::MockFn<std::size_t(std::string &&)> fn;
      std::string taken;
      fn.mockImplementation([&taken](std::string &&s) {
        taken = std::move(s);
        return taken.size();
      });
      cest::expect(fn(std::string("abc"))).toBe(std::size_t(3));
      cest::expect(taken).toBe(std::string("abc"));
      cest::expect(fn).toHaveBeenCalledWith("abc");
    });

    cest::it("are copied once, for the record", []() {
      cest::MockFn<int(const Counted &)> fn;
      fn.mockImplementation([](const Counted &c) { return c.Copies; });
      cest::expect(fn(Counted{})).toBe(0);
      // One copy for the record, one by calls().
      cest::expect(std::get<0>(fn.calls().front()).Copies).toBe(2);
    });

    cest::it("are those of the caller in a spy", []() {
      auto fn = cest::spy([](const Shape &s, int &n) { n = s.sides(); });
      int sides = 0;
      fn(Square{}, sides);
      cest::expect(sides).toBe(4);
    });

    cest::it("are printed by a strict mock that takes a reference", []() {
      auto fn = cest::MockFn<void(int &)>::strict("inc");
      int value = 7;
      cest::expect(failureOf([&] {
        fn(value);
      })).toMatch("unexpected call (7) of strict mock inc");
    });
  });

  cest::describe("results", []() {
    cest::it("record returned values and throws", []() {
      cest::MockFn<int(int)> fn;
      fn.mockImplementation([](int x) {
          return x + 1;
        }).mockThrowOnce(std::runtime_error("x"));
      cest::expect(cest::Void([&] {
        fn(0);
      })).toThrowType<std::runtime_error>();
      fn(3);
      const auto results = fn.results();
      cest::expect(results.size()).toBe(size_t(2));
      cest::expect(results[0].Returned).toBe(false);
      cest::expect(results[1].Returned).toBe(true);
      cest::expect(*results[1].Value).toBe(4);
    });

    cest::it("are cleared by mockClear", []() {
      cest::MockFn<int()> fn;
      fn();
      fn.mockClear();
      cest::expect(fn.results().empty()).toBe(true);
    });
  });

  cest::describe("a mock cleared during a call", []() {
    cest::it("forgets the call that cleared it", []() {
      cest::MockFn<void()> log;
      log.mockImplementation([&log]() { log.mockClear(); });
      log();
      cest::expect(log).Not().toHaveBeenCalled();
      cest::expect(log.results()).toBeEmpty();
    });

    cest::it("still returns the value of that call", []() {
      cest::MockFn<int()> fn;
      fn.mockImplementation([&fn]() {
        fn.mockReset();
        return 7;
      });
      cest::expect(fn()).toBe(7);
      cest::expect(fn.results()).toBeEmpty();
      cest::expect(fn()).toBe(0);
    });

    cest::it("keeps the result of the calls made since", []() {
      cest::MockFn<int(int)> fn;
      fn.mockImplementation([&fn](int x) {
        if (x == 1) {
          fn.mockClear();
          fn(2);
        }
        return x * 10;
      });
      cest::expect(fn(1)).toBe(10);
      cest::expect(fn).toHaveBeenCalledTimes(1);
      cest::expect(fn).toHaveReturnedWith(20);
      cest::expect(fn).Not().toHaveReturnedWith(10);
    });

    cest::it("keeps them when the call that cleared it throws", []() {
      cest::MockFn<void(int)> fn;
      fn.mockImplementation([&fn](int x) {
        if (x == 1) {
          fn.mockClear();
          fn(2);
          throw std::runtime_error("boom");
        }
      });
      cest::expect(cest::Void([&fn]() { fn(1); })).toThrow();
      cest::expect(fn).toHaveReturnedTimes(1);
    });
  });

  cest::describe("return matchers", []() {
    cest::it("toHaveReturned", []() {
      cest::MockFn<int()> fn;
      cest::expect(fn).Not().toHaveReturned();
      fn();
      cest::expect(fn).toHaveReturned();
      cest::expect(failureOf([&] { cest::expect(fn).Not().toHaveReturned(); }))
          .toBe(std::string("expect(mock).not.toHaveReturned()\n"
                            "  received: [1 result(s): 0]"));
    });

    cest::it("toHaveReturnedTimes skips calls that threw", []() {
      cest::MockFn<int()> fn;
      fn.mockReturnValue(1).mockThrowOnce(std::runtime_error("x"));
      cest::expect(cest::Void([&] { fn(); })).toThrowType<std::runtime_error>();
      fn();
      fn();
      cest::expect(fn).toHaveReturnedTimes(2);
      cest::expect(fn).Not().toHaveReturnedTimes(3);
      cest::expect(failureOf([&] { cest::expect(fn).toHaveReturnedTimes(3); }))
          .toBe(std::string("expect(mock).toHaveReturnedTimes(3)\n"
                            "  received: [3 result(s): threw, 1, 1]"));
    });

    cest::it("toHaveReturnedWith takes values and matchers", []() {
      cest::MockFn<std::string(int)> fn;
      fn.mockImplementation(
          [](int x) { return std::string(static_cast<std::size_t>(x), 'a'); });
      fn(1);
      fn(2);
      cest::expect(fn).toHaveReturnedWith("aa");
      cest::expect(fn).Not().toHaveReturnedWith("aaa");
      cest::expect(fn).toHaveReturnedWith(cest::any<std::string>());
      cest::expect(fn).toHaveReturnedWith(cest::that<std::string>(
          [](const std::string &s) { return s.size() == 1; }));
      cest::expect(failureOf([&] { cest::expect(fn).toHaveReturnedWith("b"); }))
          .toBe(std::string("expect(mock).toHaveReturnedWith(\"b\")\n"
                            "  received: [2 result(s): \"a\", \"aa\"]"));
    });

    cest::it("toHaveLastReturnedWith looks at the last call", []() {
      cest::MockFn<int(int)> fn;
      fn.mockImplementation([](int x) { return x * x; });
      cest::expect(fn).Not().toHaveLastReturnedWith(0);
      fn(2);
      fn(3);
      cest::expect(fn).toHaveLastReturnedWith(9);
      cest::expect(fn).Not().toHaveLastReturnedWith(4);
      fn.mockThrowOnce(std::runtime_error("x"));
      cest::expect(cest::Void([&] {
        fn(4);
      })).toThrowType<std::runtime_error>();
      cest::expect(fn).Not().toHaveLastReturnedWith(16);
    });

    cest::it("list at most 10 results", []() {
      cest::MockFn<int()> fn;
      for (int i = 0; i < 12; ++i)
        fn();
      cest::expect(failureOf([&] {
        cest::expect(fn).toHaveReturnedTimes(1);
      })).toMatch("0, 0, ...]");
    });
  });

  cest::describe("strict mocks", []() {
    cest::it("fail on a call with nothing configured", []() {
      auto fn = cest::MockFn<int(int, std::string)>::strict("fetch");
      cest::expect(fn.isStrict()).toBe(true);
      cest::expect(failureOf([&] { fn(1, "a"); }))
          .toBe(std::string("unexpected call (1, \"a\") of strict mock fetch: "
                            "it has no implementation, return value or once "
                            "entry"));
      cest::expect(fn).toHaveBeenCalledTimes(1);
    });

    cest::it("accept configured calls", []() {
      auto fn = cest::MockFn<int()>::strict();
      fn.mockReturnValueOnce(1);
      cest::expect(fn()).toBe(1);
      cest::expect(failureOf([&] {
        fn();
      })).toMatch("unexpected call () of strict mock <unnamed>");
      fn.mockReturnValue(2);
      cest::expect(fn()).toBe(2);
    });

    cest::it("work on a void mock", []() {
      auto fn = cest::MockFn<void(int)>::strict("log");
      cest::expect(failureOf([&] {
        fn(3);
      })).toMatch("unexpected call (3) of strict mock log");
      fn.mockImplementation([](int) {});
      fn(4);
      cest::expect(fn).toHaveReturnedTimes(1);
    });

    cest::it("are not strict by default", []() {
      cest::MockFn<int()> fn;
      cest::expect(fn.isStrict()).toBe(false);
      cest::expect(fn()).toBe(0);
    });

    cest::it("soft-fail inside cest::soft", []() {
      auto fn = cest::MockFn<int()>::strict("soft");
      auto &failures = cest::detail::softState().Failures;
      const std::size_t before = failures.size();
      cest::soft([&] {
        cest::expect(fn()).toBe(0); // Recorded, so the call goes on.
        fn();
      });
      const std::size_t recorded = failures.size() - before;
      const std::string first =
          recorded > 0 ? failures[before].Message : std::string();
      failures.resize(before); // The test itself passes.
      cest::expect(recorded).toBe(size_t(2));
      cest::expect(first).toMatch("unexpected call () of strict mock soft");
    });
  });
}
