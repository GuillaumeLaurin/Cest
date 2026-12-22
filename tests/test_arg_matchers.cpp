// Argument matchers in toHaveBeenCalledWith: cest::any, cest::anything and
// cest::that, with MockFn and spy().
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

bool containsInvoice(const std::string &body) {
  return body.find("invoice") != std::string::npos;
}

} // namespace

TEST_SUITE("argument matchers") {
  cest::describe("cest::anything", []() {
    cest::it("matches any argument, next to literal ones", []() {
      cest::MockFn<void(std::string, int)> log;
      log("started", 42);
      cest::expect(log).toHaveBeenCalledWith(cest::anything(), 42);
      cest::expect(log).Not().toHaveBeenCalledWith(cest::anything(), 41);
    });

    cest::it("can stand for every argument", []() {
      cest::MockFn<void(int, int)> mock;
      mock(1, 2);
      cest::expect(mock).toHaveBeenCalledWith(cest::anything(),
                                              cest::anything());
    });

    cest::it("needs a recorded call", []() {
      cest::MockFn<void(int)> mock;
      cest::expect(mock).Not().toHaveBeenCalledWith(cest::anything());
    });
  });

  cest::describe("cest::any<T>", []() {
    cest::it("matches any argument of that type", []() {
      cest::MockFn<void(std::string, std::string)> send;
      send("alice", "hello");
      cest::expect(send).toHaveBeenCalledWith(cest::any<std::string>(),
                                              std::string("hello"));
      cest::expect(send).Not().toHaveBeenCalledWith(cest::any<std::string>(),
                                                    std::string("bye"));
    });
  });

  cest::describe("cest::that<T>", []() {
    cest::it("matches the arguments its predicate accepts", []() {
      cest::MockFn<void(std::string, std::string)> sendEmail;
      sendEmail("bob", "your invoice is ready");
      cest::expect(sendEmail).toHaveBeenCalledWith(
          cest::any<std::string>(), cest::that<std::string>(containsInvoice));
      cest::expect(sendEmail).Not().toHaveBeenCalledWith(
          cest::any<std::string>(),
          cest::that<std::string>(
              [](const std::string &body) { return body.empty(); }));
    });

    cest::it("takes a lambda on numbers", []() {
      cest::MockFn<int(int)> mock;
      mock(7);
      cest::expect(mock).toHaveBeenCalledWith(
          cest::that<int>([](int n) { return n > 5; }, "greater than 5"));
      cest::expect(mock).Not().toHaveBeenCalledWith(
          cest::that<int>([](int n) { return n > 10; }));
    });

    cest::it("looks at every recorded call", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      mock(20);
      cest::expect(mock).toHaveBeenCalledWith(
          cest::that<int>([](int n) { return n > 10; }));
    });
  });

  cest::describe("literal arguments next to matchers", []() {
    cest::it("are converted to the argument's type", []() {
      cest::MockFn<void(long, std::string)> mock;
      mock(3L, "x");
      cest::expect(mock).toHaveBeenCalledWith(3, cest::anything());
      cest::expect(mock).toHaveBeenCalledWith(cest::anything(), "x");
    });
  });

  cest::describe("spy()", []() {
    cest::it("accepts argument matchers too", []() {
      auto add = cest::spy([](int a, int b) { return a + b; });
      cest::expect(add(2, 3)).toBe(5);
      cest::expect(add).toHaveBeenCalledWith(
          2, cest::that<int>([](int b) { return b % 2 == 1; }, "odd"));
      cest::expect(add).Not().toHaveBeenCalledWith(cest::anything(), 4);
    });
  });

  cest::describe("failure messages", []() {
    cest::it("name the matchers", []() {
      cest::MockFn<void(std::string, int)> mock;
      mock("a", 1);
      const auto msg = messageOf([&] {
        cest::expect(mock).toHaveBeenCalledWith(
            cest::any<std::string>(),
            cest::that<int>([](int n) { return n > 1; }, "n > 1"));
      });
      cest::expect(has(msg, "toHaveBeenCalledWith(any<std::string>, "
                            "that(n > 1))"))
          .toBe(true);
      cest::expect(has(msg, "\n  received: [1 call(s)")).toBe(true);
    });

    cest::it("name anything and print literals", []() {
      cest::MockFn<void(int, int)> mock;
      mock(1, 1);
      const auto msg = messageOf([&] {
        cest::expect(mock).toHaveBeenCalledWith(cest::anything(), 2);
      });
      cest::expect(has(msg, "toHaveBeenCalledWith(anything, 2)")).toBe(true);
    });

    cest::it("print the negated form", []() {
      cest::MockFn<void(int)> mock;
      mock(1);
      const auto msg = messageOf([&] {
        cest::expect(mock).Not().toHaveBeenCalledWith(cest::anything());
      });
      cest::expect(has(msg, "expect(mock).not.toHaveBeenCalledWith(anything)"))
          .toBe(true);
    });

    cest::it("give readable type names", []() {
      cest::expect(cest::any<int>().description())
          .toBe(std::string("any<int>"));
      cest::expect(cest::any<std::string>().description())
          .toBe(std::string("any<std::string>"));
    });
  });
}
