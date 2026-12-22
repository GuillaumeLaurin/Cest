// How values are printed in failure messages: cest::Printer, std::formatter,
// operator<<, quoting, and the places that use it (diffs, mock call lists,
// it.each names).
#include "cest/core.hpp"
#include "cest/mocks/mock.hpp"

#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace {

struct Order {
  int Id;
  bool operator==(const Order &other) const { return Id == other.Id; }
};

struct Point {
  int X, Y;
  bool operator==(const Point &other) const {
    return X == other.X && Y == other.Y;
  }
};

struct Opaque {
  int Value;
  bool operator==(const Opaque &other) const { return Value == other.Value; }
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

template <> struct cest::Printer<Order> {
  static std::string print(const Order &o) {
    return "Order#" + std::to_string(o.Id);
  }
};

#if CEST_HAS_STD_FORMAT
template <> struct std::formatter<Point> : std::formatter<std::string> {
  auto format(const Point &p, std::format_context &ctx) const {
    return std::formatter<std::string>::format(
        "(" + std::to_string(p.X) + ", " + std::to_string(p.Y) + ")", ctx);
  }
};
#endif

TEST_SUITE("printers") {
  cest::describe("cest::Printer", []() {
    cest::it("prints a type that has one", []() {
      cest::expect(cest::detail::toStringSafe(Order{7}))
          .toBe(std::string("Order#7"));
    });

    cest::it("is used in failure messages", []() {
      const auto msg =
          messageOf([] { cest::expect(Order{1}).toEqual(Order{2}); });
      cest::expect(has(msg, "expect(Order#1).toEqual(Order#2)")).toBe(true);
    });

    cest::it("prints the elements of containers", []() {
      const auto msg = messageOf([] {
        cest::expect(std::vector<Order>{{1}, {2}})
            .toEqual(std::vector<Order>{{1}, {3}});
      });
      cest::expect(has(msg, "[Order#1, Order#2]")).toBe(true);
      cest::expect(has(msg, "got Order#2, expected Order#3")).toBe(true);
    });
  });

#if CEST_HAS_STD_FORMAT
  cest::describe("std::formatter", []() {
    cest::it("prints a type that has one", []() {
      cest::expect(cest::detail::toStringSafe(Point{1, 2}))
          .toBe(std::string("(1, 2)"));
    });

    cest::it("is used for container elements", []() {
      cest::expect(cest::detail::toStringSafe(std::vector<Point>{{1, 2}}))
          .toBe(std::string("[(1, 2)]"));
    });
  });
#endif

  cest::describe("without a printer", []() {
    cest::it("prints <non-printable>", []() {
      cest::expect(cest::detail::toStringSafe(Opaque{1}))
          .toBe(std::string("<non-printable>"));
    });
  });

  cest::describe("built-in values", []() {
    cest::it("quotes strings, so \"1\" and 1 differ", []() {
      cest::expect(cest::detail::toStringSafe(std::string("1")))
          .toBe(std::string("\"1\""));
      cest::expect(cest::detail::toStringSafe(1)).toBe(std::string("1"));
      const char *text = "abc";
      cest::expect(cest::detail::toStringSafe(text))
          .toBe(std::string("\"abc\""));
    });

    cest::it("escapes quotes, backslashes and control characters", []() {
      cest::expect(cest::detail::toStringSafe(std::string("a\"b\\c\n\x01")))
          .toBe(std::string("\"a\\\"b\\\\c\\n\\x01\""));
    });

    cest::it("quotes chars", []() {
      cest::expect(cest::detail::toStringSafe('x')).toBe(std::string("'x'"));
    });

    cest::it("prints bools as true / false", []() {
      cest::expect(cest::detail::toStringSafe(true)).toBe(std::string("true"));
      cest::expect(cest::detail::toStringSafe(false))
          .toBe(std::string("false"));
    });

    cest::it("quotes strings inside containers and maps", []() {
      cest::expect(
          cest::detail::toStringSafe(std::map<std::string, int>{{"a", 1}}))
          .toBe(std::string("[{\"a\": 1}]"));
    });

    cest::it("prints a null C string as nullptr", []() {
      const char *none = nullptr;
      cest::expect(cest::detail::toStringSafe(none))
          .toBe(std::string("nullptr"));
    });
  });

  cest::describe("mock call lists", []() {
    cest::it("print the arguments of every call", []() {
      cest::MockFn<void(int, std::string)> mock;
      mock(1, "a");
      mock(2, "b");
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenCalledWith(3, "c"); });
      cest::expect(has(msg, "[2 call(s): (1, \"a\"), (2, \"b\")]")).toBe(true);
    });

    cest::it("use cest::Printer for the arguments", []() {
      cest::MockFn<int(Order)> mock;
      mock(Order{4});
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenCalledWith(Order{5}); });
      cest::expect(has(msg, "[1 call(s): (Order#4)]")).toBe(true);
    });

    cest::it("list the first 10 calls", []() {
      cest::MockFn<void(int)> mock;
      for (int i = 0; i < 12; ++i)
        mock(i);
      const auto msg =
          messageOf([&] { cest::expect(mock).toHaveBeenCalledWith(99); });
      cest::expect(has(msg, "(9), \xE2\x80\xA6 (2 more)]")).toBe(true);
    });
  });

  cest::describe("it.each names", []() {
    cest::it("write strings and chars without quotes", []() {
      cest::expect(cest::detail::printedRow(
                       std::make_tuple(std::string("sqlite"), 'x', true)))
          .toEqual(std::vector<std::string>{"sqlite", "x", "true"});
    });

    cest::it("use cest::Printer", []() {
      cest::expect(cest::detail::printedRow(Order{3}))
          .toEqual(std::vector<std::string>{"Order#3"});
    });
  });
}

// it.each rows of a type with a Printer get readable names.
TEST_SUITE("printers: it.each") {
  cest::it.each<Order>({{1}, {2}})("{0} is positive", [](const Order &o) {
    cest::expect(o.Id).toBeGreaterThan(0);
  });
}
