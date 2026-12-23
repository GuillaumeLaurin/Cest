// cest::forAll and the cest::gen generators: passing properties, minimal
// counterexamples after shrinking, reproducibility, options, soft mode and
// context messages. The --seed and --property-cases options are checked by
// test_property_fixture.cpp (the "property_" tests).
#include "cest/core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <ostream>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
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

/// The text after "counterexample: " on its line.
std::string counterexample(const std::string &failure) {
  const std::string key = "counterexample: ";
  const auto at = failure.find(key);
  if (at == std::string::npos)
    return "<none>";
  const auto start = at + key.size();
  return failure.substr(start, failure.find('\n', start) - start);
}

struct Point {
  int X;
  int Y;
};

std::ostream &operator<<(std::ostream &os, const Point &p) {
  return os << "Point{" << p.X << ", " << p.Y << "}";
}

} // namespace

template <> struct cest::Arbitrary<Point> {
  static cest::gen::Gen<Point> make() {
    return cest::gen::build<Point>(cest::gen::inRange(-100, 100),
                                   cest::gen::inRange(-100, 100));
  }
};

TEST_SUITE("property") {
  cest::describe("forAll", []() {
    cest::it("passes a property that holds", []() {
      cest::forAll([](const std::vector<int> &v) {
        auto r = v;
        std::reverse(r.begin(), r.end());
        std::reverse(r.begin(), r.end());
        cest::expect(r).toEqual(v);
      });
    });

    cest::it("runs 100 cases by default, or the given count", []() {
      int calls = 0;
      cest::forAll([&calls](int) { ++calls; });
      cest::expect(calls).toBe(100);
      calls = 0;
      cest::forAll(cest::PropertyOptions{.Cases = 37},
                   [&calls](bool) { ++calls; });
      cest::expect(calls).toBe(37);
    });

    cest::it("generates different inputs for each call", []() {
      std::vector<int> first, second;
      cest::forAll([&first](int x) { first.push_back(x); });
      cest::forAll([&second](int x) { second.push_back(x); });
      cest::expect(first == second).toBe(false);
    });

    cest::it("is reproducible with a seed", []() {
      const auto run = [] {
        return failureOf([] {
          cest::forAll(cest::PropertyOptions{.Seed = 42},
                       [](const std::vector<int> &v) {
                         cest::expect(v.size()).toBeLessThan(size_t(5));
                       });
        });
      };
      const std::string once = run();
      cest::expect(once).toMatch("seed: 42 (rerun with --seed=42)");
      cest::expect(run()).toBe(once);
    });

    cest::it("reports the case number and the original failure", []() {
      const std::string failure = failureOf([] {
        cest::forAll([](int x) { cest::expect(x).toBeLessThan(50); });
      });
      cest::expect(failure).toMatch("property failed after ");
      cest::expect(failure).toMatch(" case(s), shrunk ");
      cest::expect(failure).toMatch("\n  expect(50).toBeLessThan(50)");
    });

    cest::it("fails on an exception", []() {
      const std::string failure = failureOf([] {
        cest::forAll([](int x) {
          if (x > 3)
            throw std::runtime_error("too big");
        });
      });
      cest::expect(counterexample(failure)).toBe(std::string("(4)"));
      cest::expect(failure).toMatch("threw: too big");
    });

    cest::it("keeps the context messages of the failing case", []() {
      const std::string failure = failureOf([] {
        cest::forAll([](int x) {
          CEST_CAPTURE(x);
          cest::expect(x).toBeLessThan(10);
        });
      });
      cest::expect(failure).toMatch("x := 10");
    });

    cest::it("records one soft failure in soft mode", []() {
      auto &failures = cest::detail::softState().Failures;
      const std::size_t before = failures.size();
      cest::soft([] {
        cest::forAll([](int x) { cest::expect(x).toBeLessThan(20); });
      });
      const std::size_t recorded = failures.size() - before;
      const std::string message =
          recorded > 0 ? failures[before].Message : std::string();
      failures.resize(before); // The test itself passes.
      cest::expect(recorded).toBe(size_t(1));
      cest::expect(counterexample(message)).toBe(std::string("(20)"));
    });
  });

  cest::describe("shrinking", []() {
    cest::it("finds the boundary of an integer property", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](int x) { cest::expect(x).toBeLessThan(50); });
      }))).toBe(std::string("(50)"));
      cest::expect(counterexample(failureOf([] {
        cest::forAll(
            [](long long x) { cest::expect(x).toBeGreaterThan(-7LL); });
      }))).toBe(std::string("(-7)"));
    });

    cest::it("shrinks unsigned and extreme values", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll(cest::PropertyOptions{.Cases = 500},
                     [](unsigned x) { cest::expect(x).toBeLessThan(1000u); });
      }))).toBe(std::string("(1000)"));
    });

    cest::it("shrinks every argument", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](int a, int b) { cest::expect(a < b).toBe(true); });
      }))).toBe(std::string("(0, 0)"));
    });

    cest::it("shrinks a vector to its smallest failing form", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](const std::vector<int> &v) {
          for (int x : v)
            cest::expect(x).toBeLessThan(10);
        });
      }))).toBe(std::string("([10])"));
    });

    cest::it("shrinks a string", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](const std::string &s) {
          cest::expect(s.find('z') == std::string::npos).toBe(true);
        });
      }))).toBe(std::string("(\"z\")"));
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](const std::string &s) {
          cest::expect(s.size()).toBeLessThan(size_t(3));
        });
      }))).toBe(std::string("(\"aaa\")"));
    });

    cest::it("shrinks a double close to the boundary", []() {
      double found = 0;
      const std::string failure = failureOf([&found] {
        cest::forAll([&found](double x) {
          found = x;
          cest::expect(x).toBeLessThan(10.5);
        });
      });
      cest::expect(failure).toMatch("property failed");
      // The last value checked is a passing shrink candidate or the
      // counterexample; the counterexample is within 1 of the boundary.
      const double shown = std::stod(counterexample(failure).substr(1));
      cest::expect(shown).toBeGreaterThanOrEqual(10.5);
      cest::expect(shown).toBeLessThan(11.5);
    });

    cest::it("shrinks a bool to false and an optional to nullopt", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll(
            [](bool b, int x) { cest::expect(b && x > 5).toBe(true); });
      }))).toBe(std::string("(false, 0)"));
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](const std::optional<int> &o) {
          cest::expect(o.has_value()).toBe(true);
        });
      }))).toBe(std::string("(nullopt)"));
    });

    cest::it("shrinks tuples and pairs", []() {
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](const std::pair<int, int> &p) {
          // In long long: two ints can overflow an int.
          cest::expect(static_cast<long long>(p.first) + p.second)
              .toBeLessThan(1LL);
        });
      }))).toMatch("1");
    });

    cest::it("stops after MaxShrinks steps", []() {
      const std::string failure = failureOf([] {
        cest::forAll(cest::PropertyOptions{.Cases = 100, .MaxShrinks = 0},
                     [](int x) { cest::expect(x).toBe(0); });
      });
      cest::expect(failure).toMatch("shrunk 0 time(s)");
    });
  });

  cest::describe("generators", []() {
    cest::it("inRange stays in range and shrinks toward 0 or a bound", []() {
      cest::forAll(cest::gen::inRange(-3, 3), [](int x) {
        cest::expect(x).toBeGreaterThanOrEqual(-3);
        cest::expect(x).toBeLessThanOrEqual(3);
      });
      cest::expect(counterexample(failureOf([] {
        cest::forAll(cest::gen::inRange(10, 20),
                     [](int x) { cest::expect(x).toBeLessThan(15); });
      }))).toBe(std::string("(15)"));
      cest::expect(counterexample(failureOf([] {
        cest::forAll(cest::gen::inRange(-20, -10),
                     [](int x) { cest::expect(x).toBeGreaterThan(-15); });
      }))).toBe(std::string("(-15)"));
      cest::expect(cest::Void([] {
        (void)cest::gen::inRange(2, 1);
      })).toThrowType<std::invalid_argument>();
    });

    cest::it("realInRange stays in range", []() {
      cest::forAll(cest::gen::realInRange(0.5, 2.5), [](double x) {
        cest::expect(x).toBeGreaterThanOrEqual(0.5);
        cest::expect(x).toBeLessThan(2.5);
      });
      cest::expect(cest::Void([] {
        (void)cest::gen::realInRange(1.0, 1.0);
      })).toThrowType<std::invalid_argument>();
    });

    cest::it("map transforms values and shrinks through them", []() {
      const auto even =
          cest::gen::inRange(0, 100).map([](int x) { return 2 * x; });
      cest::forAll(even, [](int x) { cest::expect(x % 2).toBe(0); });
      cest::expect(counterexample(failureOf([even] {
        cest::forAll(even, [](int x) { cest::expect(x).toBeLessThan(50); });
      }))).toBe(std::string("(50)"));
    });

    cest::it("filter keeps the matching values while shrinking", []() {
      const auto odd = cest::gen::filter(cest::gen::inRange(0, 1000),
                                         [](int x) { return x % 2 == 1; });
      cest::forAll(odd, [](int x) { cest::expect(x % 2).toBe(1); });
      // The rejected even values are looked past, so shrinking reaches the
      // smallest odd counterexample whatever the seed.
      for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const std::string shown = counterexample(failureOf([odd, seed] {
          cest::forAll(cest::PropertyOptions{.Seed = seed}, odd,
                       [](int x) { cest::expect(x).toBeLessThan(11); });
        }));
        cest::expect(shown).toBe(std::string("(11)"));
      }
    });

    cest::it("filter shrinks past runs of rejected values", []() {
      // Six values in seven are rejected: the minimum is still reached.
      const auto sevens = cest::gen::filter(cest::gen::inRange(0, 5000),
                                            [](int x) { return x % 7 == 0; });
      for (std::uint64_t seed = 1; seed <= 10; ++seed) {
        const std::string shown = counterexample(failureOf([sevens, seed] {
          cest::forAll(cest::PropertyOptions{.Seed = seed}, sevens,
                       [](int x) { cest::expect(x).toBeLessThan(100); });
        }));
        cest::expect(shown).toBe(std::string("(105)"));
      }
    });

    cest::it("filter fails when nothing passes", []() {
      const auto never =
          cest::gen::inRange(0, 10).filter([](int) { return false; });
      cest::expect(cest::Void([never] { cest::forAll(never, [](int) {}); }))
          .toThrowMessage("cest::gen::filter: no generated value passed the "
                          "filter in 100 tries; generate the values directly "
                          "instead");
    });

    cest::it("elements picks among values and shrinks toward the first", []() {
      const auto colour =
          cest::gen::elements<std::string>({"red", "green", "blue"});
      std::set<std::string> seen;
      cest::forAll(colour, [&seen](const std::string &c) { seen.insert(c); });
      cest::expect(seen.size()).toBe(size_t(3));
      cest::expect(counterexample(failureOf([colour] {
        cest::forAll(colour, [](const std::string &c) {
          cest::expect(c).toBe(std::string("blue"));
        });
      }))).toBe(std::string("(\"red\")"));
      cest::expect(cest::Void([] {
        (void)cest::gen::elements(std::vector<int>{});
      })).toThrowType<std::invalid_argument>();
    });

    cest::it("oneOf picks one of the generators", []() {
      const auto g = cest::gen::oneOf(cest::gen::inRange(0, 9),
                                      cest::gen::inRange(100, 109));
      bool low = false, high = false;
      cest::forAll(g, [&](int x) {
        cest::expect(x < 10 || (x >= 100 && x < 110)).toBe(true);
        low = low || x < 10;
        high = high || x >= 100;
      });
      cest::expect(low && high).toBe(true);
    });

    cest::it("just, tuple, vectorOf, containerOf and optional", []() {
      cest::forAll(cest::gen::just(7), [](int x) { cest::expect(x).toBe(7); });
      cest::forAll(cest::gen::tuple(cest::gen::just(1), cest::gen::string()),
                   [](const std::tuple<int, std::string> &t) {
                     cest::expect(std::get<0>(t)).toBe(1);
                   });
      cest::forAll(cest::gen::vectorOf(cest::gen::inRange(1, 2)),
                   [](const std::vector<int> &v) {
                     for (int x : v)
                       cest::expect(x >= 1 && x <= 2).toBe(true);
                   });
      cest::forAll(
          cest::gen::containerOf<std::set<int>>(cest::gen::inRange(0, 5)),
          [](const std::set<int> &s) {
            cest::expect(s.size()).toBeLessThanOrEqual(size_t(6));
          });
      cest::forAll(cest::gen::optional(cest::gen::just(3)),
                   [](const std::optional<int> &o) {
                     cest::expect(!o || *o == 3).toBe(true);
                   });
    });

    cest::it("character and string generate printable ASCII", []() {
      cest::forAll([](char c, const std::string &s) {
        cest::expect(c >= ' ' && c <= '~').toBe(true);
        for (char x : s)
          cest::expect(x >= ' ' && x <= '~').toBe(true);
      });
      cest::forAll(
          cest::gen::string(cest::gen::elements({'x', 'y'})),
          [](const std::string &s) {
            cest::expect(s.find_first_not_of("xy")).toBe(std::string::npos);
          });
    });

    cest::it("a custom Arbitrary builds structs that shrink", []() {
      cest::forAll(
          [](Point p) { cest::expect(p.X >= -100 && p.X <= 100).toBe(true); });
      cest::expect(counterexample(failureOf([] {
        cest::forAll([](Point p) { cest::expect(p.X).toBeLessThan(3); });
      }))).toBe(std::string("(Point{3, 0})"));
    });

    cest::it("arbitrary covers the fundamental types", []() {
      cest::forAll([](short, unsigned char, long double, float, std::uint64_t,
                      std::int8_t) {});
    });
  });
}
