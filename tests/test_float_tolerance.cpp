// toBeWithinAbsolute, toBeWithinRelative and toBeWithinUlps, and the ULP
// distance behind them.
#include "cest/core.hpp"

#include <array>
#include <cmath>
#include <limits>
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

template <typename T> T next(T x, int steps = 1) {
  for (int i = 0; i < steps; ++i)
    x = std::nextafter(x, std::numeric_limits<T>::infinity());
  return x;
}

template <typename T> std::uint64_t ulps(T a, T b) {
  return cest::detail::ulpDistance(a, b).value_or(~std::uint64_t(0));
}

constexpr double Inf = std::numeric_limits<double>::infinity();
constexpr double NaN = std::numeric_limits<double>::quiet_NaN();

} // namespace

TEST_SUITE("float tolerance") {
  cest::describe("ulpDistance", []() {
    cest::it("counts neighbours", []() {
      cest::expect(ulps(1.0, 1.0)).toBe(std::uint64_t(0));
      cest::expect(ulps(1.0, next(1.0))).toBe(std::uint64_t(1));
      cest::expect(ulps(next(1.0, 7), 1.0)).toBe(std::uint64_t(7));
      cest::expect(ulps(1.0f, next(1.0f, 3))).toBe(std::uint64_t(3));
    });

    cest::it("crosses binades", []() {
      // 1 is the bottom of its binade; its lower neighbour is in the one
      // below, with half the spacing.
      const double below = std::nextafter(1.0, 0.0);
      cest::expect(ulps(below, next(1.0, 2))).toBe(std::uint64_t(3));
      cest::expect(ulps(0.5, 2.0))
          .toBe(std::uint64_t(2) << (std::numeric_limits<double>::digits - 1));
    });

    cest::it("treats +0 and -0 as equal", []() {
      cest::expect(ulps(0.0, -0.0)).toBe(std::uint64_t(0));
      cest::expect(ulps(-0.0f, 0.0f)).toBe(std::uint64_t(0));
    });

    cest::it("counts subnormals", []() {
      const double tiny = std::numeric_limits<double>::denorm_min();
      cest::expect(ulps(0.0, tiny)).toBe(std::uint64_t(1));
      cest::expect(ulps(tiny, tiny * 5)).toBe(std::uint64_t(4));
      const double min = std::numeric_limits<double>::min();
      cest::expect(ulps(std::nextafter(min, 0.0), next(min)))
          .toBe(std::uint64_t(2));
    });

    cest::it("adds both sides for opposite signs", []() {
      const double tiny = std::numeric_limits<double>::denorm_min();
      cest::expect(ulps(-tiny, tiny)).toBe(std::uint64_t(2));
      cest::expect(ulps(-tiny * 2, 0.0)).toBe(std::uint64_t(2));
    });

    cest::it("has no distance for NaN or different infinities", []() {
      cest::expect(cest::detail::ulpDistance(NaN, 1.0).has_value()).toBe(false);
      cest::expect(cest::detail::ulpDistance(Inf, -Inf).has_value())
          .toBe(false);
      cest::expect(cest::detail::ulpDistance(Inf, 1.0).has_value()).toBe(false);
      cest::expect(ulps(Inf, Inf)).toBe(std::uint64_t(0));
    });

    cest::it("saturates instead of overflowing", []() {
      const long double big = std::numeric_limits<long double>::max();
      cest::expect(ulps(-big, big) > std::uint64_t(0)).toBe(true);
      cest::expect(ulps(std::numeric_limits<double>::lowest(),
                        std::numeric_limits<double>::max()) >
                   (std::uint64_t(1) << 62))
          .toBe(true);
    });

    cest::it("works on long double", []() {
      cest::expect(ulps(1.0L, next(1.0L, 5))).toBe(std::uint64_t(5));
      cest::expect(ulps(-0.0L, 0.0L)).toBe(std::uint64_t(0));
    });
  });

  cest::describe("toBeWithinUlps", []() {
    cest::it("passes within the distance", []() {
      cest::expect(next(1.0, 4)).toBeWithinUlps(1.0, 4);
      cest::expect(next(1.0, 5)).Not().toBeWithinUlps(1.0, 4);
      cest::expect(next(1.0f, 2)).toBeWithinUlps(1.0, 2);
      cest::expect(-0.0).toBeWithinUlps(0.0, 0);
    });

    cest::it("shows the distance", []() {
      cest::expect(
          failureOf([] { cest::expect(next(1.0, 5)).toBeWithinUlps(1.0, 4); }))
          .toBe(std::string("expect(1).toBeWithinUlps(1, 4)\n"
                            "  actual:   1.0000000000000011\n"
                            "  expected: 1\n"
                            "  distance: 5 ULP(s)"));
    });

    cest::it("matches infinities only to themselves, and never NaN", []() {
      cest::expect(Inf).toBeWithinUlps(Inf, 0);
      cest::expect(Inf).Not().toBeWithinUlps(-Inf, 1000);
      cest::expect(std::numeric_limits<double>::max())
          .Not()
          .toBeWithinUlps(Inf, 1000);
      cest::expect(NaN).Not().toBeWithinUlps(NaN, 1000);
      cest::expect(failureOf([] {
        cest::expect(NaN).toBeWithinUlps(1.0, 1);
      })).toMatch("distance: NaN is never within a tolerance");
    });
  });

  cest::describe("toBeWithinAbsolute", []() {
    cest::it("passes within the margin", []() {
      cest::expect(0.1 + 0.2).toBeWithinAbsolute(0.3, 1e-15);
      cest::expect(1.0).toBeWithinAbsolute(1.5, 0.5);
      cest::expect(1.0).Not().toBeWithinAbsolute(1.5, 0.4);
      cest::expect(-1.0).Not().toBeWithinAbsolute(1.0, 1.0);
      cest::expect(Inf).toBeWithinAbsolute(Inf, 0);
      cest::expect(NaN).Not().toBeWithinAbsolute(NaN, 1e9);
    });

    cest::it("shows the distance", []() {
      cest::expect(
          failureOf([] { cest::expect(1.0).toBeWithinAbsolute(1.25, 0.125); }))
          .toBe(std::string("expect(1).toBeWithinAbsolute(1.25, 0.125)\n"
                            "  actual:   1\n"
                            "  expected: 1.25\n"
                            "  distance: 0.25"));
    });
  });

  cest::describe("toBeWithinRelative", []() {
    cest::it("scales with the values", []() {
      cest::expect(1.0e12 + 1.0e5).toBeWithinRelative(1.0e12, 1e-6);
      cest::expect(1.0e12 + 1.0e7).Not().toBeWithinRelative(1.0e12, 1e-6);
      cest::expect(1.0e-12).toBeWithinRelative(1.0000001e-12, 1e-6);
      cest::expect(0.0).toBeWithinRelative(-0.0, 0);
      cest::expect(1.0).Not().toBeWithinRelative(-1.0, 1.0);
      cest::expect(NaN).Not().toBeWithinRelative(1.0, 1.0);
    });

    cest::it("shows the relative and absolute distance", []() {
      cest::expect(failureOf([] {
        cest::expect(1.5).toBeWithinRelative(2.0, 0.125);
      })).toMatch("distance: 0.25 relative (0.5 absolute)");
    });
  });

  cest::describe("containers", []() {
    cest::it("compare element by element", []() {
      const std::vector<double> got{1.0, next(2.0, 2), 3.0};
      cest::expect(got).toBeWithinUlps(std::vector<double>{1, 2, 3}, 2);
      cest::expect(got).Not().toBeWithinUlps(std::vector<double>{1, 2, 3}, 1);
      cest::expect(got).toBeWithinAbsolute(std::array<double, 3>{1, 2, 3},
                                           1e-9);
      cest::expect(std::array<float, 2>{1e6f, 2e6f})
          .toBeWithinRelative(std::vector<double>{1.000001e6, 2e6}, 1e-5);
    });

    cest::it("report the first element that differs", []() {
      cest::expect(failureOf([] {
        cest::expect(std::vector<double>{1, 2.5, 4})
            .toBeWithinAbsolute(std::vector<double>{1, 2, 3}, 0.1);
      })).toMatch("element [1]: 2.5 vs 2, distance 0.5");
    });

    cest::it("fail on different sizes", []() {
      cest::expect(std::vector<double>{1, 2})
          .Not()
          .toBeWithinAbsolute(std::vector<double>{1, 2, 3}, 1);
      cest::expect(failureOf([] {
        cest::expect(std::vector<double>{1, 2, 3})
            .toBeWithinAbsolute(std::vector<double>{1, 2}, 1);
      })).toMatch("sizes differ: 3 vs 2 expected");
    });

    cest::it("say why a negated comparison failed", []() {
      cest::expect(failureOf([] {
        cest::expect(std::vector<double>{1})
            .Not()
            .toBeWithinUlps(std::vector<double>{1}, 0);
      })).toMatch("every element is within");
    });
  });
}
