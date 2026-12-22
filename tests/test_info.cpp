// cest::Info and CEST_CAPTURE: context messages added to the failures of
// their scope. The run-level report (exceptions, ordering) is checked by
// test_info_fixture.cpp.
#include "cest/core.hpp"

#include <string>
#include <vector>

namespace {

std::string failureOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return "<no failure>";
}

struct Point {
  int X;
  int Y;
  bool operator==(const Point &) const = default;
};

} // namespace

template <> struct cest::Printer<Point> {
  static std::string print(const Point &p) {
    return "(" + std::to_string(p.X) + ", " + std::to_string(p.Y) + ")";
  }
};

TEST_SUITE("context messages") {
  cest::describe("cest::Info", []() {
    cest::it("joins strings and printed values", []() {
      const auto message = failureOf([] {
        cest::Info context("user ", 42, " at ", Point{1, 2});
        cest::expect(1).toBe(2);
      });
      cest::expect(message).toBe(
          std::string("expect(1).toBe(2)\n  info: user 42 at (1, 2)"));
    });

    cest::it("shows nested scopes outermost first", []() {
      const auto message = failureOf([] {
        cest::Info outer("outer");
        {
          cest::Info gone("gone");
        }
        cest::Info inner("inner");
        cest::expect(1).toBe(2);
      });
      cest::expect(message).toBe(
          std::string("expect(1).toBe(2)\n  info: outer\n  info: inner"));
    });

    cest::it("leaves nothing once its scope ends", []() {
      {
        cest::Info context("temporary");
      }
      cest::expect(cest::detail::infoState().Messages.empty()).toBe(true);
      cest::expect(failureOf([] {
        cest::expect(1).toBe(2);
      })).toBe(std::string("expect(1).toBe(2)"));
    });

    cest::it("goes with soft failures too", []() {
      {
        cest::Info context("row 3");
        cest::softExpect(1).toBe(2);
      }
      auto &failures = cest::detail::softState().Failures;
      const std::string message = failures.at(0).Message;
      failures.clear();
      cest::expect(message).toBe(
          std::string("expect(1).toBe(2)\n  info: row 3"));
    });

    cest::it("is kept when an exception leaves its scope", []() {
      cest::detail::infoState().Unwound.clear();
      try {
        cest::Info outer("outer");
        cest::Info inner("inner");
        throw std::runtime_error("boom");
      } catch (const std::runtime_error &) {
      }
      const auto unwound = cest::detail::infoState().Unwound;
      cest::detail::infoState().Unwound.clear();
      cest::expect(unwound).toEqual(std::vector<std::string>{"outer", "inner"});
    });
  });

  cest::describe("CEST_CAPTURE", []() {
    cest::it("prints each name with its value", []() {
      const auto message = failureOf([] {
        const int width = 3;
        const std::string name = "box";
        CEST_CAPTURE(width, name, width * 2);
        cest::expect(width).toBe(0);
      });
      cest::expect(message).toBe(
          std::string("expect(3).toBe(0)\n  info: width := 3, name := "
                      "\"box\", width * 2 := 6"));
    });

    cest::it("splits names at top-level commas only", []() {
      cest::expect(cest::detail::splitCaptureNames(
                       "f(a, b), v[1], \"x, y\", ',' , g({1, 2})"))
          .toEqual(std::vector<std::string>{"f(a, b)", "v[1]", "\"x, y\"",
                                            "','", "g({1, 2})"});
    });
  });
}
