// Every kind of expectation reports the line of its expect() call.
#include "cest/core.hpp"
#include "mocks.hpp"

#include <string>

#if CEST_HAS_SOURCE_LOCATION

#include <source_location>

CEST_MATCHER(isEvenAt, int, [](int v) { return v % 2 == 0; }, "even number");

namespace {

/// Where the AssertionError thrown by `check` says it comes from.
cest::detail::SourceLocation locationOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.where();
  }
  throw cest::AssertionError("the check did not fail");
}

bool endsWith(const std::string &text, const std::string &suffix) {
  return text.size() >= suffix.size() &&
         text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

/// A helper that checks a value for its caller: failures point at the caller.
void expectPositive(
    int value, std::source_location where = std::source_location::current()) {
  cest::expect(value > 0, where).toBe(true);
}

} // namespace

// The expect() under test must stay on the line after `__LINE__ + 1`.
// clang-format off
TEST_SUITE("expect: failure location") {
  cest::describe("is the line of the expect() call", []() {
    cest::it("for a built-in matcher", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { cest::expect(1).toBe(2); });
      cest::expect(where.line()).toBe(line);
      cest::expect(endsWith(where.file_name(), "test_location.cpp"))
          .toBe(true);
    });

    cest::it("after .Not()", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { cest::expect(1).Not().toBe(1); });
      cest::expect(where.line()).toBe(line);
    });

    cest::it("for a matcher with a diff", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { cest::expect(std::string("abc")).toBe("abd"); });
      cest::expect(where.line()).toBe(line);
    });

    cest::it("for a CEST_MATCHER", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { cest::expect(3).isEvenAt(); });
      cest::expect(where.line()).toBe(line);
    });

    cest::it("for toThrow", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { cest::expect(cest::Void([] {})).toThrow(); });
      cest::expect(where.line()).toBe(line);
    });

    cest::it("for a mock", []() {
      cest::MockFn<void()> mock;
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([&] { cest::expect(mock).toHaveBeenCalled(); });
      cest::expect(where.line()).toBe(line);
    });

    cest::it("for a call order", []() {
      cest::CallOrder order;
      cest::MockFn<void()> first{order};
      cest::MockFn<void()> second{order};
      second();
      first();
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([&] { cest::expect(order).toHaveCalledInOrder(first, second); });
      cest::expect(where.line()).toBe(line);
    });
  });

  cest::describe("can be passed on by a helper", []() {
    cest::it("so the failure points at the helper's caller", []() {
      const unsigned line = __LINE__ + 1;
      const auto where = locationOf([] { expectPositive(-1); });
      cest::expect(where.line()).toBe(line);
    });
  });
}
// clang-format on

#endif // CEST_HAS_SOURCE_LOCATION
