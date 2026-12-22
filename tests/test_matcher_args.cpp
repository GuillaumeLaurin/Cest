// CEST_MATCHER_ARGS: custom matchers that take arguments, stacked with
// CEST_MATCHERs without arguments on the same type.
#include "cest/core.hpp"

#include <string>
#include <vector>

namespace {

struct Response {
  int Status;
  std::string Body;
};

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

// Two matchers with arguments and one without, on the same type, in that
// order.
CEST_MATCHER_ARGS(
    toBeWithin, int, (int low, int high),
    [](int v, int low, int high) { return low <= v && v <= high; },
    "value within range");

CEST_MATCHER(
    toBeOddNumber, int, [](int v) { return v % 2 != 0; }, "odd number");

CEST_MATCHER_ARGS(
    toBeMultipleOf, int, (int divisor),
    [](int v, int divisor) { return divisor != 0 && v % divisor == 0; },
    "multiple");

// Arguments of class types, converted from the call's arguments.
CEST_MATCHER_ARGS(
    toHaveStatus, Response, (int status, std::string body),
    [](const Response &r, int status, const std::string &body) {
      return r.Status == status && r.Body.find(body) != std::string::npos;
    },
    "status and body");

CEST_MATCHER_ARGS(
    toContainAll, std::vector<int>, (std::vector<int> wanted),
    [](const std::vector<int> &v, const std::vector<int> &wanted) {
      for (int w : wanted) {
        bool found = false;
        for (int x : v)
          found = found || x == w;
        if (!found)
          return false;
      }
      return true;
    },
    "every wanted element");

template <> struct cest::Printer<Response> {
  static std::string print(const Response &r) {
    return "Response(" + std::to_string(r.Status) + ")";
  }
};

TEST_SUITE("matchers with arguments") {
  cest::describe("CEST_MATCHER_ARGS", []() {
    cest::it("passes the arguments to the predicate", []() {
      cest::expect(5).toBeWithin(1, 10);
      cest::expect(42).Not().toBeWithin(1, 10);
      cest::expect(12).toBeMultipleOf(3);
      cest::expect(12).Not().toBeMultipleOf(5);
    });

    cest::it("stacks with matchers without arguments", []() {
      cest::expect(9).toBeOddNumber();
      cest::expect(9).toBeWithin(0, 9);
      cest::expect(9).toBeMultipleOf(3);
      cest::expect(9).toBeGreaterThan(8);
      cest::expect(8).Not().toBeOddNumber();
    });

    cest::it("converts the arguments to the parameter types", []() {
      const Response ok{200, "all good"};
      cest::expect(ok).toHaveStatus(200, "good");
      cest::expect(ok).Not().toHaveStatus(404, "good");
      cest::expect(std::vector<int>{1, 2, 3})
          .toContainAll(std::vector<int>{3, 1});
      cest::expect(5).toBeWithin(4L, 6L);
    });
  });

  cest::describe("failure messages", []() {
    cest::it("print the arguments and the description", []() {
      const auto msg = messageOf([] { cest::expect(42).toBeWithin(1, 10); });
      cest::expect(has(msg, "expect(42).toBeWithin(1, 10)\n  value within "
                            "range"))
          .toBe(true);
    });

    cest::it("print the negated form", []() {
      const auto msg =
          messageOf([] { cest::expect(5).Not().toBeWithin(1, 10); });
      cest::expect(has(msg, "expect(5).not.toBeWithin(1, 10)")).toBe(true);
    });

    cest::it("print the arguments like values", []() {
      const auto msg = messageOf(
          [] { cest::expect(Response{500, "x"}).toHaveStatus(200, "ok"); });
      cest::expect(has(msg, "expect(Response(500)).toHaveStatus(200, \"ok\")"))
          .toBe(true);
    });

    cest::it("leave matchers without arguments unchanged", []() {
      const auto msg = messageOf([] { cest::expect(4).toBeOddNumber(); });
      cest::expect(has(msg, "expect(4).toBeOddNumber(odd number)")).toBe(true);
    });
  });
}
