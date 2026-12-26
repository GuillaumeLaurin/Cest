#include "cest/core.hpp"

#include <array>
#include <cfloat>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define EXPECT_THROWS(expr) cest::expect(cest::Void([&]() { expr; })).toThrow()

TEST_SUITE("expect: toBe / toEqual") {
  cest::describe("toBe", []() {
    cest::it("passes for equal values", []() {
      cest::expect(42).toBe(42);
      cest::expect(std::string("hello")).toBe(std::string("hello"));
    });
    cest::it("fails for different values",
             []() { EXPECT_THROWS(cest::expect(1).toBe(2)); });
    cest::it(".Not() passes for different values",
             []() { cest::expect(1).Not().toBe(2); });
    cest::it(".Not() fails for equal values",
             []() { EXPECT_THROWS(cest::expect(5).Not().toBe(5)); });
  });

  cest::describe("toEqual", []() {
    cest::it("passes for identical integers",
             []() { cest::expect(100).toEqual(100); });
    cest::it("fails for different integers",
             []() { EXPECT_THROWS(cest::expect(1).toEqual(2)); });
  });

  cest::describe("floating-point values", []() {
    cest::it("compares different types by value", []() {
      cest::expect(0.5f).toBe(0.5);
      cest::expect(0.5).toEqual(0.5f);
      cest::expect(0.5).toBe(0.5L);
      cest::expect(0.1f).Not().toBe(0.1);
      EXPECT_THROWS(cest::expect(0.5f).toBe(0.25));
    });
    cest::it("ignores the padding of long double", []() {
      long double a, b;
      std::memset(&a, 0x00, sizeof(a));
      std::memset(&b, 0xff, sizeof(b));
      volatile long double value = 0.1L;
      a = value;
      b = value;
      cest::expect(a).toBe(b);
      cest::expect(a).toEqual(b);
    });
    cest::it("takes NaN as equal to NaN only", []() {
      const double nan = std::numeric_limits<double>::quiet_NaN();
      cest::expect(nan).toBe(nan);
      cest::expect(nan).toBe(-nan);
      cest::expect(nan).toEqual(std::numeric_limits<float>::quiet_NaN());
      cest::expect(nan).Not().toBe(1.0);
      cest::expect(1.0).Not().toBe(nan);
    });
    cest::it("tells 0.0 from -0.0", []() {
      cest::expect(0.0).Not().toBe(-0.0);
      cest::expect(0.0).Not().toEqual(-0.0f);
      cest::expect(-0.0f).toBe(-0.0);
    });
  });
}

TEST_SUITE("expect: signed and unsigned integers") {
  cest::it("are equal when their values are", []() {
    const std::vector<int> three{1, 2, 3};
    cest::expect(three.size()).toBe(3);
    cest::expect(-1).Not().toBe(4294967295U);
    cest::expect(4294967295U).Not().toEqual(-1);
    cest::expect(std::size_t(-1)).Not().toBe(-1);
    EXPECT_THROWS(cest::expect(-1).toBe(4294967295U));
  });
  cest::it("are ordered by value", []() {
    cest::expect(-1).toBeLessThan(1U);
    cest::expect(-1).toBeLessThanOrEqual(1U);
    cest::expect(1U).toBeGreaterThan(-1);
    cest::expect(1U).toBeGreaterThanOrEqual(-1);
    cest::expect(2U).toBeLessThanOrEqual(2);
    cest::expect(1U).Not().toBeLessThan(-1);
    cest::expect(1U).Not().toBeLessThan(1);
  });
  cest::it("are found by value in a container", []() {
    const std::vector<int> values{-1, 2};
    cest::expect(values).toContain(2U);
    cest::expect(values).Not().toContain(4294967295U);
    cest::expect(values).Not().toContainEqual(4294967295U);
  });
  cest::it("keep comparing with bool and characters", []() {
    cest::expect(true).toBe(1U);
    cest::expect('a').toBe(97U);
    cest::expect(u8'a').toBe(97);
  });
  cest::it("leave NaN out of every order", []() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    cest::expect(nan).Not().toBeGreaterThanOrEqual(1);
    cest::expect(nan).Not().toBeLessThanOrEqual(1);
  });
}

TEST_SUITE("expect: toStrictEqual") {
  cest::describe("scalaires — même type", []() {
    cest::it("passes for identical ints",
             []() { cest::expect(42).toStrictEqual(42); });
    cest::it("passes for identical strings", []() {
      cest::expect(std::string("hello")).toStrictEqual(std::string("hello"));
    });
    cest::it("fails for different ints",
             []() { EXPECT_THROWS(cest::expect(1).toStrictEqual(2)); });
    cest::it(".Not() passes for different ints",
             []() { cest::expect(1).Not().toStrictEqual(2); });
    cest::it(".Not() fails for identical ints",
             []() { EXPECT_THROWS(cest::expect(5).Not().toStrictEqual(5)); });
  });

  cest::describe("scalaires — types différents", []() {
    cest::it(".Not() passes for int vs double (type mismatch)",
             []() { cest::expect(42).Not().toStrictEqual(42.0); });
    cest::it("fails for int vs double without .Not()",
             []() { EXPECT_THROWS(cest::expect(42).toStrictEqual(42.0)); });
    cest::it(".Not() passes for float vs double (type mismatch)",
             []() { cest::expect(1.0f).Not().toStrictEqual(1.0); });
  });

  cest::describe("containers — std::vector", []() {
    cest::it("passes for identical vectors", []() {
      cest::expect(std::vector<int>{1, 2, 3})
          .toStrictEqual(std::vector<int>{1, 2, 3});
    });
    cest::it("fails for vectors with different values", []() {
      EXPECT_THROWS(cest::expect(std::vector<int>{1, 2, 3})
                        .toStrictEqual(std::vector<int>{1, 9, 3}));
    });
    cest::it("error message shows first mismatch index", []() {
      bool caught = false;
      try {
        cest::expect(std::vector<int>{1, 2, 3})
            .toStrictEqual(std::vector<int>{1, 9, 3});
      } catch (const cest::AssertionError &e) {
        caught = true;
        cest::expect(std::string(e.what())).toMatch("index 1");
      }
      cest::expect(caught).toBeTruthy();
    });
    cest::it("fails for vectors with different sizes", []() {
      EXPECT_THROWS(cest::expect(std::vector<int>{1, 2})
                        .toStrictEqual(std::vector<int>{1, 2, 3}));
    });
    cest::it(".Not() passes for vectors with different values", []() {
      cest::expect(std::vector<int>{1, 2, 3})
          .Not()
          .toStrictEqual(std::vector<int>{1, 9, 3});
    });
    cest::it(".Not() fails for identical vectors", []() {
      EXPECT_THROWS(cest::expect(std::vector<int>{1, 2, 3})
                        .Not()
                        .toStrictEqual(std::vector<int>{1, 2, 3}));
    });
  });

  cest::describe("containers — std::array", []() {
    cest::it("passes for identical arrays", []() {
      cest::expect(std::array<int, 3>{1, 2, 3})
          .toStrictEqual(std::array<int, 3>{1, 2, 3});
    });
    cest::it("fails for arrays with different values", []() {
      EXPECT_THROWS(cest::expect(std::array<int, 3>{1, 2, 3})
                        .toStrictEqual(std::array<int, 3>{1, 2, 99}));
    });
    cest::it(".Not() passes for arrays with different values", []() {
      cest::expect(std::array<int, 3>{1, 2, 3})
          .Not()
          .toStrictEqual(std::array<int, 3>{1, 2, 99});
    });
  });
}

namespace {
/// Puts every element in one bucket, so that the order of insertion decides
/// the order of iteration.
struct OneBucket {
  std::size_t operator()(int) const { return 0; }
};
using IntSet = std::unordered_set<int, OneBucket>;
using IntMap = std::unordered_map<int, int, OneBucket>;

std::string strictEqualMessage(const auto &value, const auto &expected) {
  try {
    cest::expect(value).toStrictEqual(expected);
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return std::string();
}
} // namespace

TEST_SUITE("expect: unordered containers") {
  cest::it("are equal in any order", []() {
    const IntSet a{1, 2, 3};
    const IntSet b{3, 2, 1};
    cest::expect(*a.begin()).Not().toBe(*b.begin());
    cest::expect(a).toStrictEqual(b);
    cest::expect(IntMap{{1, 10}, {2, 20}})
        .toStrictEqual(IntMap{{2, 20}, {1, 10}});
    cest::expect(std::unordered_multiset<int, OneBucket>{1, 2, 2})
        .toStrictEqual(std::unordered_multiset<int, OneBucket>{2, 1, 2});
  });
  cest::it("are equal in any order inside another container", []() {
    const std::vector<IntSet> sets{{1, 2, 3}, {4, 5}};
    cest::expect(sets).toStrictEqual(std::vector<IntSet>{{3, 2, 1}, {5, 4}});
    cest::expect(sets).toContainEqual(IntSet{5, 4});
    cest::expect(sets).Not().toContainEqual(IntSet{4, 6});
  });
  cest::it("differ when an element does", []() {
    cest::expect(IntSet{1, 2}).Not().toStrictEqual(IntSet{1, 3});
    cest::expect(IntSet{1, 2}).Not().toStrictEqual(IntSet{1, 2, 3});
    cest::expect(IntMap{{1, 10}}).Not().toStrictEqual(IntMap{{1, 11}});
  });
  cest::it("name the element that differs, not an index", []() {
    cest::expect(strictEqualMessage(IntSet{1, 2}, IntSet{3, 2, 1}))
        .toMatch("missing element: 3");
    cest::expect(strictEqualMessage(IntSet{1, 2, 3}, IntSet{2, 1}))
        .toMatch("unexpected element: 3");
    cest::expect(
        strictEqualMessage(IntMap{{1, 10}, {2, 20}}, IntMap{{2, 21}, {1, 10}}))
        .toMatch("mismatch at key 2: got ");
  });
}

TEST_SUITE("expect: toBeTruthy / toBeFalsy") {
  cest::describe("toBeTruthy", []() {
    cest::it("passes for true", []() { cest::expect(true).toBeTruthy(); });
    cest::it("passes for non-zero int",
             []() { cest::expect(42).toBeTruthy(); });
    cest::it("fails for false",
             []() { EXPECT_THROWS(cest::expect(false).toBeTruthy()); });
    cest::it(".Not() passes for false",
             []() { cest::expect(false).Not().toBeTruthy(); });
  });

  cest::describe("toBeFalsy", []() {
    cest::it("passes for false", []() { cest::expect(false).toBeFalsy(); });
    cest::it("passes for 0", []() { cest::expect(0).toBeFalsy(); });
    cest::it("fails for true",
             []() { EXPECT_THROWS(cest::expect(true).toBeFalsy()); });
    cest::it(".Not() passes for true",
             []() { cest::expect(true).Not().toBeFalsy(); });
  });
}

TEST_SUITE("expect: toBeGreaterThan / toBeLessThan") {
  cest::describe("toBeGreaterThan", []() {
    cest::it("passes when value is greater",
             []() { cest::expect(10).toBeGreaterThan(5); });
    cest::it("fails when value is smaller",
             []() { EXPECT_THROWS(cest::expect(3).toBeGreaterThan(10)); });
    cest::it(".Not() passes when value is smaller",
             []() { cest::expect(3).Not().toBeGreaterThan(10); });
  });

  cest::describe("toBeLessThan", []() {
    cest::it("passes when value is smaller",
             []() { cest::expect(2).toBeLessThan(5); });
    cest::it("fails when value is greater",
             []() { EXPECT_THROWS(cest::expect(9).toBeLessThan(3)); });
    cest::it(".Not() passes when value is greater",
             []() { cest::expect(9).Not().toBeLessThan(3); });
  });
}

TEST_SUITE("expect: toBeGreaterThanOrEqual / toBeLessThanOrEqual") {
  cest::describe("toBeGreaterThanOrEqual", []() {
    cest::it("passes when value is greater",
             []() { cest::expect(10).toBeGreaterThanOrEqual(5); });
    cest::it("passes when value is equal",
             []() { cest::expect(10).toBeGreaterThanOrEqual(10); });
    cest::it("fails when value is smaller", []() {
      EXPECT_THROWS(cest::expect(3).toBeGreaterThanOrEqual(5));
    });
    cest::it(".Not() passes when value is smaller",
             []() { cest::expect(3).Not().toBeGreaterThanOrEqual(5); });
  });
  cest::describe("toBeLessThanOrEqual", []() {
    cest::it("passes when value is smaller",
             []() { cest::expect(5).toBeLessThanOrEqual(5); });
    cest::it("passes when value is equal",
             []() { cest::expect(10).toBeLessThanOrEqual(10); });
    cest::it("fails when value is greater",
             []() { EXPECT_THROWS(cest::expect(5).toBeLessThanOrEqual(3)); });
    cest::it(".Not() passes when value is smaller",
             []() { cest::expect(5).Not().toBeLessThanOrEqual(3); });
  });
}

TEST_SUITE("expect: toBeNaN / toBeFinite / toBeInfinite") {
  // https://en.cppreference.com/w/cpp/numeric/math/isnan.html
  cest::describe("toBeNaN", []() {
    cest::it("passes when the value is NaN", []() {
      cest::expect(NAN).toBeNaN();
      cest::expect(INFINITY - INFINITY).toBeNaN();
    });
    cest::it("fails when the value is not NaN", []() {
      EXPECT_THROWS(cest::expect(INFINITY).toBeNaN());
      EXPECT_THROWS(cest::expect(0.0).toBeNaN());
      EXPECT_THROWS(cest::expect(DBL_MIN / 2.0).toBeNaN());
    });
    cest::it(".Not() passes when the value is not NaN", []() {
      cest::expect(INFINITY).Not().toBeNaN();
      cest::expect(0.0).Not().toBeNaN();
      cest::expect(DBL_MIN / 2.0).Not().toBeNaN();
    });
  });

  // https://en.cppreference.com/w/cpp/numeric/math/isfinite
  cest::describe("toBeFinite", []() {
    cest::it("passes when the value is finite", []() {
      cest::expect(0.0).toBeFinite();
      cest::expect(DBL_MIN / 2.0).toBeFinite();
    });
    cest::it("fails when the value is not finite", []() {
      EXPECT_THROWS(cest::expect(NAN).toBeFinite());
      EXPECT_THROWS(cest::expect(INFINITY).toBeFinite());
      EXPECT_THROWS(cest::expect(HUGE_VAL).toBeFinite());
      EXPECT_THROWS(cest::expect(exp(800)).toBeFinite());
    });
    cest::it(".Not() passes when the value is not finite", []() {
      cest::expect(NAN).Not().toBeFinite();
      cest::expect(INFINITY).Not().toBeFinite();
      cest::expect(-INFINITY).Not().toBeFinite();
      cest::expect(HUGE_VAL).Not().toBeFinite();
      cest::expect(std::exp(800)).Not().toBeFinite();
    });
  });

  // https://en.cppreference.com/w/cpp/numeric/math/isinf.html
  cest::describe("toBeInfinite", []() {
    cest::it("passes when the value is infinite", []() {
      cest::expect(INFINITY).toBeInfinite();
      cest::expect(std::numeric_limits<double>::infinity()).toBeInfinite();
      cest::expect(std::exp(800)).toBeInfinite();
    });
    cest::it("fails when the value is not infinite", []() {
      EXPECT_THROWS(cest::expect(NAN).toBeInfinite());
      EXPECT_THROWS(
          cest::expect(std::numeric_limits<double>::max()).toBeInfinite());
      EXPECT_THROWS(cest::expect(0.0).toBeInfinite());
      EXPECT_THROWS(cest::expect(DBL_MIN / 2.0).toBeInfinite());
    });
    cest::it(".Not() passes when the value is not infinite", []() {
      cest::expect(NAN).Not().toBeInfinite();
      cest::expect(std::numeric_limits<double>::max()).Not().toBeInfinite();
      cest::expect(0.0).Not().toBeInfinite();
      cest::expect(DBL_MIN / 2.0).Not().toBeInfinite();
    });
  });
}

TEST_SUITE("expect: toBeCloseTo") {
  cest::describe("toBeCloseTo (float)", []() {
    cest::it("passes when the value is close to with a precision of 2",
             []() { cest::expect(16.1000202f).toBeCloseTo(16.101000f); });
    cest::it("passes when the value is close to with a precision of 4",
             []() { cest::expect(16.1000202f).toBeCloseTo(16.100021f, 4); });
    cest::it("passes when the value is close to with a precision of 7",
             []() { cest::expect(16.1000202f).toBeCloseTo(16.10002021f, 6); });
    cest::it("fails when the value is not close enough", []() {
      EXPECT_THROWS(cest::expect(16.1000202f).toBeCloseTo(16.1005f, 6));
    });
    cest::it(".Not() passes when the value is not close enough", []() {
      cest::expect(16.1000202f).Not().toBeCloseTo(16.1005f, 6);
    });
  });
  cest::describe("toBeCloseTo (double)", []() {
    cest::it("passes when the value is close to with a precision of 2",
             []() { cest::expect(16.1000202).toBeCloseTo(16.101000); });
    cest::it("passes when the value is close to with a precision of 4",
             []() { cest::expect(16.1000202).toBeCloseTo(16.100021, 4); });
    cest::it("passes when the value is close to with a precision of 7",
             []() { cest::expect(16.1000202).toBeCloseTo(16.10002021, 6); });
    cest::it("fails when the value is not close enough", []() {
      EXPECT_THROWS(cest::expect(16.1000202).toBeCloseTo(16.1005, 6));
    });
    cest::it(".Not() passes when the value is not close enough",
             []() { cest::expect(16.1000202).Not().toBeCloseTo(16.1005, 6); });
  });
}

TEST_SUITE("expect: toMatch") {
  cest::describe("toMatch (substring)", []() {
    cest::it("passes when substring is present", []() {
      cest::expect(std::string("hello world")).toMatch("world");
      cest::expect(std::string("hello world")).toMatch(std::string("hello"));
    });
    cest::it("fails when substring is absent", []() {
      EXPECT_THROWS(cest::expect(std::string("hello")).toMatch("xyz"));
    });
    cest::it(".Not() passes when substring is absent",
             []() { cest::expect(std::string("hello")).Not().toMatch("xyz"); });
    cest::it(".Not() fails when substring is present", []() {
      EXPECT_THROWS(cest::expect(std::string("hello")).Not().toMatch("hello"));
    });
  });

  cest::describe("toMatch (regex)", []() {
    cest::it("passes when regex matches", []() {
      cest::expect(std::string("hello123")).toMatch(cest::Regex{"[0-9]+"});
    });
    cest::it("fails when regex does not match", []() {
      EXPECT_THROWS(
          cest::expect(std::string("hello")).toMatch(cest::Regex{"[0-9]+"}));
    });
    cest::it(".Not() passes when regex does not match", []() {
      cest::expect(std::string("hello")).Not().toMatch(cest::Regex{"[0-9]+"});
    });
    cest::it(".Not() fails when regex matches", []() {
      EXPECT_THROWS(cest::expect(std::string("hello123"))
                        .Not()
                        .toMatch(cest::Regex{"[0-9]+"}));
    });
  });
}

TEST_SUITE("expect: toStartWith") {
  cest::describe("toStartWith", []() {
    cest::it("passes when string starts with prefix", []() {
      cest::expect(std::string("hello world")).toStartWith("hello");
      cest::expect(std::string("hello world"))
          .toStartWith(std::string("hello"));
    });
    cest::it("fails when string does not start with prefix", []() {
      EXPECT_THROWS(
          cest::expect(std::string("hello world")).toStartWith("world"));
    });
    cest::it(".Not() passes when string does not start with prefix", []() {
      cest::expect(std::string("hello world")).Not().toStartWith("world");
    });
    cest::it(".Not() fails when string starts with prefix", []() {
      EXPECT_THROWS(
          cest::expect(std::string("hello world")).Not().toStartWith("hello"));
    });
  });
}

TEST_SUITE("expect: toEndWith") {
  cest::describe("toEndWith", []() {
    cest::it("passes when string ends with suffix", []() {
      cest::expect(std::string("hello world")).toEndWith("world");
      cest::expect(std::string("hello world")).toEndWith(std::string("world"));
    });
    cest::it("fails when string does not end with suffix", []() {
      EXPECT_THROWS(
          cest::expect(std::string("hello world")).toEndWith("hello"));
    });
    cest::it(".Not() passes when string does not end with suffix", []() {
      cest::expect(std::string("hello world")).Not().toEndWith("hello");
    });
    cest::it(".Not() fails when string ends with suffix", []() {
      EXPECT_THROWS(
          cest::expect(std::string("hello world")).Not().toEndWith("world"));
    });
  });
}

TEST_SUITE("expect: toContain") {
  cest::describe("vector of integers", []() {
    const std::vector<int> v = {1, 2, 3, 4};

    cest::it("passes when element is present",
             [v]() { cest::expect(v).toContain(3); });
    cest::it("fails when element is absent",
             [v]() { EXPECT_THROWS(cest::expect(v).toContain(99)); });
    cest::it(".Not() passes when element is absent",
             [v]() { cest::expect(v).Not().toContain(99); });
    cest::it(".Not() fails when element is present",
             [v]() { EXPECT_THROWS(cest::expect(v).Not().toContain(1)); });
  });

  cest::describe("vector of strings", []() {
    const std::vector<std::string> v = {"foo", "bar", "baz"};

    cest::it("passes when string is present",
             [v]() { cest::expect(v).toContain(std::string("bar")); });
    cest::it(".Not() passes when string is absent",
             [v]() { cest::expect(v).Not().toContain(std::string("qux")); });
  });
}

TEST_SUITE("expect: container matchers — std::vector") {
  cest::describe("toContain", []() {
    const std::vector<int> v = {10, 20, 30};

    cest::it("passes when element is present",
             [v]() { cest::expect(v).toContain(20); });
    cest::it("fails when element is absent",
             [v]() { EXPECT_THROWS(cest::expect(v).toContain(99)); });
    cest::it(".Not() passes when element is absent",
             [v]() { cest::expect(v).Not().toContain(99); });
    cest::it(".Not() fails when element is present",
             [v]() { EXPECT_THROWS(cest::expect(v).Not().toContain(10)); });
  });

  cest::describe("toContainEqual", []() {
    const std::vector<std::vector<int>> v = {{1, 2}, {3, 4}, {5, 6}};

    cest::it("passes for a matching nested vector",
             [v]() { cest::expect(v).toContainEqual(std::vector<int>{3, 4}); });
    cest::it("fails when no element matches", [v]() {
      EXPECT_THROWS(cest::expect(v).toContainEqual(std::vector<int>{7, 8}));
    });
    cest::it(".Not() passes when no element matches", [v]() {
      cest::expect(v).Not().toContainEqual(std::vector<int>{7, 8});
    });
  });

  cest::describe("toHaveLength", []() {
    const std::vector<int> v = {1, 2, 3};
    const std::vector<int> empty = {};

    cest::it("passes for the correct length",
             [v]() { cest::expect(v).toHaveLength(3); });
    cest::it("fails for the wrong length",
             [v]() { EXPECT_THROWS(cest::expect(v).toHaveLength(99)); });
    cest::it("passes for length 0 on empty vector",
             [empty]() { cest::expect(empty).toHaveLength(0); });
  });

  cest::describe("toBeEmpty", []() {
    const std::vector<int> empty = {};
    const std::vector<int> nonempty = {1};

    cest::it("passes on empty vector",
             [empty]() { cest::expect(empty).toBeEmpty(); });
    cest::it("fails on non-empty vector", [nonempty]() {
      EXPECT_THROWS(cest::expect(nonempty).toBeEmpty());
    });
    cest::it(".Not() passes on non-empty vector",
             [nonempty]() { cest::expect(nonempty).Not().toBeEmpty(); });
  });
}

TEST_SUITE("expect: container matchers — std::array") {
  cest::describe("toContain", []() {
    const std::array<int, 4> a = {1, 2, 3, 4};

    cest::it("passes when element is present",
             [a]() { cest::expect(a).toContain(3); });
    cest::it("fails when element is absent",
             [a]() { EXPECT_THROWS(cest::expect(a).toContain(99)); });
    cest::it(".Not() passes when element is absent",
             [a]() { cest::expect(a).Not().toContain(99); });
  });

  cest::describe("toContainEqual", []() {
    const std::array<int, 4> a = {1, 2, 3, 4};

    cest::it("passes for a matching element",
             [a]() { cest::expect(a).toContainEqual(3); });
    cest::it("fails when no element matches",
             [a]() { EXPECT_THROWS(cest::expect(a).toContainEqual(99)); });
    cest::it(".Not() passes when no element matches",
             [a]() { cest::expect(a).Not().toContainEqual(99); });
  });

  cest::describe("toHaveLength", []() {
    const std::array<std::string, 3> a = {"x", "y", "z"};

    cest::it("passes for the correct length",
             [a]() { cest::expect(a).toHaveLength(3); });
    cest::it("fails for the wrong length",
             [a]() { EXPECT_THROWS(cest::expect(a).toHaveLength(1)); });
  });

  cest::describe("toBeEmpty", []() {
    const std::array<int, 0> empty = {};
    const std::array<int, 3> nonempty = {1, 2, 3};

    cest::it("passes on empty array (size 0)",
             [empty]() { cest::expect(empty).toBeEmpty(); });
    cest::it("fails on non-empty array", [nonempty]() {
      EXPECT_THROWS(cest::expect(nonempty).toBeEmpty());
    });
    cest::it(".Not() passes on non-empty array",
             [nonempty]() { cest::expect(nonempty).Not().toBeEmpty(); });
  });
}

TEST_SUITE("expect: container matchers — std::map") {
  cest::describe("toContain (pair)", []() {
    const std::map<std::string, int> m = {{"a", 1}, {"b", 2}, {"c", 3}};
    using P = std::pair<const std::string, int>;

    cest::it("passes when the key-value pair is present",
             [m]() { cest::expect(m).toContain(P{"b", 2}); });
    cest::it("fails when the value differs",
             [m]() { EXPECT_THROWS(cest::expect(m).toContain(P{"b", 99})); });
    cest::it("fails when the key is absent",
             [m]() { EXPECT_THROWS(cest::expect(m).toContain(P{"z", 1})); });
    cest::it(".Not() passes when the pair is absent",
             [m]() { cest::expect(m).Not().toContain(P{"z", 1}); });
  });

  cest::describe("toHaveLength", []() {
    const std::map<int, int> m = {{1, 10}, {2, 20}};
    const std::map<int, int> empty = {};

    cest::it("passes for the correct length",
             [m]() { cest::expect(m).toHaveLength(2); });
    cest::it("passes for length 0 on empty map",
             [empty]() { cest::expect(empty).toHaveLength(0); });
  });

  cest::describe("toBeEmpty", []() {
    const std::map<int, int> empty = {};
    const std::map<int, int> nonempty = {{1, 1}};

    cest::it("passes on empty map",
             [empty]() { cest::expect(empty).toBeEmpty(); });
    cest::it("fails on non-empty map", [nonempty]() {
      EXPECT_THROWS(cest::expect(nonempty).toBeEmpty());
    });
  });
}

TEST_SUITE("expect: container matchers — std::set") {
  cest::describe("toContain", []() {
    const std::set<int> s = {10, 20, 30};

    cest::it("passes when element is present",
             [s]() { cest::expect(s).toContain(20); });
    cest::it("fails when element is absent",
             [s]() { EXPECT_THROWS(cest::expect(s).toContain(99)); });
    cest::it(".Not() passes when element is absent",
             [s]() { cest::expect(s).Not().toContain(99); });
  });

  cest::describe("toContainEqual", []() {
    const std::set<int> s = {10, 20, 30};

    cest::it("passes for a matching element",
             [s]() { cest::expect(s).toContainEqual(20); });
    cest::it("fails when no element matches",
             [s]() { EXPECT_THROWS(cest::expect(s).toContainEqual(99)); });
    cest::it(".Not() passes when no element matches",
             [s]() { cest::expect(s).Not().toContainEqual(99); });
  });

  cest::describe("toBeEmpty", []() {
    const std::set<std::string> empty = {};
    const std::set<std::string> nonempty = {"hello"};

    cest::it("passes on empty set",
             [empty]() { cest::expect(empty).toBeEmpty(); });
    cest::it("fails on non-empty set", [nonempty]() {
      EXPECT_THROWS(cest::expect(nonempty).toBeEmpty());
    });
  });

  cest::describe("toHaveLength", []() {
    const std::set<int> s = {10, 20, 30};
    const std::set<int> empty = {};

    cest::it("passes for the correct length",
             [s]() { cest::expect(s).toHaveLength(3); });
    cest::it("fails for the wrong length",
             [s]() { EXPECT_THROWS(cest::expect(s).toHaveLength(99)); });
    cest::it("passes for length 0 on empty set",
             [empty]() { cest::expect(empty).toHaveLength(0); });
    cest::it(".Not() passes for the wrong length",
             [s]() { cest::expect(s).Not().toHaveLength(99); });
    cest::it(".Not() fails for the correct length",
             [s]() { EXPECT_THROWS(cest::expect(s).Not().toHaveLength(3)); });
  });
}

TEST_SUITE("expect: container matchers — std::string as container") {
  cest::describe("toContain (char)", []() {
    const std::string s = "hello";

    cest::it("passes when char is present",
             [s]() { cest::expect(s).toContain('e'); });
    cest::it("fails when char is absent",
             [s]() { EXPECT_THROWS(cest::expect(s).toContain('z')); });
    cest::it(".Not() passes when char is absent",
             [s]() { cest::expect(s).Not().toContain('z'); });
  });

  cest::describe("toHaveLength", []() {
    const std::string s = "hello";

    cest::it("passes for the correct length",
             [s]() { cest::expect(s).toHaveLength(5); });
    cest::it("passes for length 0 on empty string",
             []() { cest::expect(std::string{}).toHaveLength(0); });
  });

  cest::describe("toBeEmpty", []() {
    cest::it("passes on empty string",
             []() { cest::expect(std::string{}).toBeEmpty(); });
    cest::it("fails on non-empty string", []() {
      EXPECT_THROWS(cest::expect(std::string{"x"}).toBeEmpty());
    });
  });
}

TEST_SUITE("expect(fn): toThrow / toThrowType") {
  cest::describe("toThrow", []() {
    cest::it("passes when function throws", []() {
      cest::expect(cest::Void([]() {
        throw std::runtime_error("boom");
      })).toThrow();
    });
    cest::it("fails when function does not throw", []() {
      bool threw = false;
      try {
        cest::expect(cest::Void([]() {})).toThrow();
      } catch (const cest::AssertionError &) {
        threw = true;
      }
      cest::expect(threw).toBeTruthy();
    });
    cest::it(".Not() passes when function does not throw",
             []() { cest::expect(cest::Void([]() {})).Not().toThrow(); });
    cest::it(".Not() fails when function throws", []() {
      bool threw = false;
      try {
        cest::expect(cest::Void([]() { throw std::runtime_error("x"); }))
            .Not()
            .toThrow();
      } catch (const cest::AssertionError &) {
        threw = true;
      }
      cest::expect(threw).toBeTruthy();
    });
  });

  cest::describe("toThrowType", []() {
    cest::it("passes when the correct type is thrown", []() {
      cest::expect(cest::Void([]() {
        throw std::runtime_error("err");
      })).toThrowType<std::runtime_error>();
    });
    cest::it("fails when a different type is thrown", []() {
      bool threw = false;
      try {
        cest::expect(cest::Void([]() {
          throw std::logic_error("logic");
        })).toThrowType<std::runtime_error>();
      } catch (const cest::AssertionError &) {
        threw = true;
      }
      cest::expect(threw).toBeTruthy();
    });
    cest::it(".Not() passes when the expected type is NOT thrown", []() {
      cest::expect(cest::Void([]() { throw std::logic_error("other"); }))
          .Not()
          .toThrowType<std::runtime_error>();
    });
    cest::it("fails when nothing is thrown but a type is expected", []() {
      bool threw = false;
      try {
        cest::expect(cest::Void([]() {})).toThrowType<std::runtime_error>();
      } catch (const cest::AssertionError &) {
        threw = true;
      }
      cest::expect(threw).toBeTruthy();
    });
  });
}

TEST_SUITE("expect(fn): toThrowMessage") {
  cest::describe("toThrowMessage", []() {
    cest::it("passes when the thrown message matches (std::string)", []() {
      cest::expect(cest::Void([]() {
        throw std::runtime_error("exact message");
      })).toThrowMessage(std::string("exact message"));
    });

    cest::it("passes when the thrown message matches (const char*)", []() {
      cest::expect(cest::Void([]() {
        throw std::runtime_error("exact message");
      })).toThrowMessage("exact message");
    });

    cest::it("fails when the message does not match", []() {
      EXPECT_THROWS(cest::expect(cest::Void([]() {
                      throw std::runtime_error("actual message");
                    })).toThrowMessage("expected message"));
    });

    cest::it("fails when nothing is thrown", []() {
      EXPECT_THROWS(
          cest::expect(cest::Void([]() {})).toThrowMessage("some message"));
    });

    cest::it(".Not() passes when the message does not match", []() {
      cest::expect(cest::Void([]() { throw std::runtime_error("actual"); }))
          .Not()
          .toThrowMessage("different");
    });

    cest::it(".Not() fails when the message matches", []() {
      EXPECT_THROWS(
          cest::expect(cest::Void([]() { throw std::runtime_error("boom"); }))
              .Not()
              .toThrowMessage("boom"));
    });

    cest::it("error message includes both strings on mismatch", []() {
      bool caught = false;
      try {
        cest::expect(cest::Void([]() {
          throw std::runtime_error("actual");
        })).toThrowMessage("expected");
      } catch (const cest::AssertionError &e) {
        caught = true;
        cest::expect(std::string(e.what())).toMatch("expected");
        cest::expect(std::string(e.what())).toMatch("actual");
      }
      cest::expect(caught).toBeTruthy();
    });
  });
}

TEST_SUITE("Hooks: beforeAll / afterAll") {
  cest::describe("beforeAll initializes before all tests", []() {
    static int counter = 0;

    cest::beforeAll([]() { counter = 10; });

    cest::it("sees the value set by beforeAll",
             []() { cest::expect(counter).toBe(10); });
    cest::it("value is unchanged between tests",
             []() { cest::expect(counter).toBe(10); });
  });

  cest::describe("afterAll runs without error", []() {
    [[maybe_unused]] static int torn_down = 0;
    cest::afterAll([]() { torn_down = 99; });
    cest::it("test runs normally", []() { cest::expect(true).toBeTruthy(); });
  });
}

TEST_SUITE("Hooks: beforeEach / afterEach") {
  cest::describe("beforeEach resets state between tests", []() {
    static int value = 0;

    cest::beforeEach([]() { value = 5; });

    cest::it("first test: value is 5", []() {
      cest::expect(value).toBe(5);
      value = 999;
    });
    cest::it("second test: value is reset to 5",
             []() { cest::expect(value).toBe(5); });
  });

  cest::describe("afterEach runs after each test", []() {
    static int calls = 0;
    static int ran = 0;

    cest::afterEach([]() { ++calls; });

    cest::it("first test", []() { ++ran; });
    cest::it("second test", []() { ++ran; });

    // Checked once the tests of the suite have run, whatever their order and
    // however many ran (all of them, or one with --exact): afterEach fired
    // once per test.
    cest::afterAll([]() {
      cest::expect(ran).toBeGreaterThan(0);
      cest::expect(calls).toBe(ran);
    });
  });
}

TEST_SUITE("nested describe: hook inheritance") {
  cest::describe("parent", []() {
    static int hook_log = 0;

    cest::beforeEach([]() { hook_log += 1; });

    cest::it("parent test sees hook_log >= 1",
             []() { cest::expect(hook_log).toBeGreaterThan(0); });

    cest::describe("child", []() {
      cest::beforeEach([]() { hook_log += 10; });

      cest::it("inherits parent beforeEach and runs its own",
               []() { cest::expect(hook_log).toBeGreaterThan(10); });
    });
  });
}

TEST_SUITE("scalar types: double") {
  cest::describe("double", []() {
    cest::it("toBeGreaterThan",
             []() { cest::expect(3.14).toBeGreaterThan(3.0); });
    cest::it("toBeLessThan", []() { cest::expect(1.5).toBeLessThan(2.0); });
  });
}

TEST_SUITE("AssertionError: formatted message") {
  cest::describe("message content", []() {
    cest::it("toBe includes both values in the message", []() {
      bool caught = false;
      try {
        cest::expect(1).toBe(2);
      } catch (const cest::AssertionError &e) {
        caught = true;
        std::string msg = e.what();
        cest::expect(msg).toContain('1');
        cest::expect(msg).toContain('2');
      }
      cest::expect(caught).toBeTruthy();
    });

    cest::it(".not. appears in a negated assertion message", []() {
      bool caught = false;
      try {
        cest::expect(5).Not().toBe(5);
      } catch (const cest::AssertionError &e) {
        caught = true;
        std::string msg = e.what();
        cest::expect(msg.find("not") != std::string::npos).toBeTruthy();
      }
      cest::expect(caught).toBeTruthy();
    });

    cest::it("toEqual also produces an AssertionError", []() {
      bool caught = false;
      try {
        cest::expect(1).Not().toEqual(1);
      } catch (const cest::AssertionError &) {
        caught = true;
      }
      cest::expect(caught).toBeTruthy();
    });
  });
}

TEST_SUITE("it.skip — individual test skipping") {
  cest::describe("skip marks a test as skipped without running its body", []() {
    static bool body_ran = false;

    cest::it.skip("skipped test — body must not execute", []() {
      body_ran = true; // must never be reached
    });

    cest::it("body_ran is still false after the skipped test",
             []() { cest::expect(body_ran).toBeFalsy(); });
  });

  cest::describe("non-skipped siblings still run", []() {
    static int ran = 0;
    static int skippedRan = 0;

    cest::it("runs (1)", []() { ++ran; });
    cest::it.skip("skipped — does not run", []() { ++skippedRan; });
    cest::it("runs (2)", []() { ++ran; });

    // Checked once the tests of the suite have run (all of them, or one with
    // --exact): what ran is not the skipped test.
    cest::afterAll([]() {
      cest::expect(ran).toBeGreaterThan(0);
      cest::expect(skippedRan).toBe(0);
    });
  });

  cest::describe("beforeEach is NOT called for skipped tests", []() {
    static int hook_calls = 0;
    static int test_calls = 0;
    static int skipped_calls = 0;

    cest::beforeEach([]() { ++hook_calls; });

    cest::it("normal test (hook fires)", []() { ++test_calls; });
    cest::it.skip("skipped (hook must not fire)", []() { ++skipped_calls; });
    cest::it("normal test again (hook fires)", []() { ++test_calls; });

    // Checked once the tests of the suite have run (all of them, or one with
    // --exact): the hook fired once per test that ran, and not for the
    // skipped one.
    cest::afterAll([]() {
      cest::expect(test_calls).toBeGreaterThan(0);
      cest::expect(hook_calls).toBe(test_calls);
      cest::expect(skipped_calls).toBe(0);
    });
  });
}

TEST_SUITE("describe.skip — entire suite skipping") {
  cest::describe("describe.skip marks all tests in the suite as skipped", []() {
    static bool inner_ran = false;

    cest::describe.skip("skipped suite", []() {
      cest::it("must not run", []() { inner_ran = true; });
      cest::it("also must not run", []() { inner_ran = true; });
    });

    cest::it("inner_ran is false — skipped suite body never executed",
             []() { cest::expect(inner_ran).toBeFalsy(); });
  });

  cest::describe("describe.skip propagates to nested describes", []() {
    static bool deep_ran = false;

    cest::describe.skip("outer skipped", []() {
      cest::describe("nested inside skipped outer", []() {
        cest::it("must not run", []() { deep_ran = true; });
      });
    });

    cest::it("deep_ran is false — nesting inside skipped describe is skipped",
             []() { cest::expect(deep_ran).toBeFalsy(); });
  });

  cest::describe("sibling describes of a skipped suite run normally", []() {
    static int sibling_ran = 0;

    cest::describe.skip("skipped sibling", []() {
      cest::it("must not run", []() { ++sibling_ran; });
    });

    cest::describe("active sibling", []() {
      cest::it("runs normally", []() { ++sibling_ran; });
    });

    // Checked once both siblings have been visited, whatever their order:
    // only the active sibling ran.
    cest::afterAll([]() { cest::expect(sibling_ran).toBe(1); });
  });
}

struct User {
  std::string name;
  int age;
  std::string email;
};

TEST_SUITE("expect: toMatchObject") {
  cest::describe("basic field matching", []() {
    const User user{"alice", 30, "alice@example.com"};

    cest::it("passes when all specified fields match", [user]() {
      cest::expect(user).toMatchObject(
          cest::PartialType<User>{}
              .field(&User::name, std::string("alice"))
              .field(&User::age, 30));
    });

    cest::it("passes when only one field is specified and matches", [user]() {
      cest::expect(user).toMatchObject(
          cest::PartialType<User>{}.field(&User::age, 30));
    });

    cest::it("ignores fields not specified in the matcher", [user]() {
      // email is not checked — only name matters here
      cest::expect(user).toMatchObject(
          cest::PartialType<User>{}.field(&User::name, std::string("alice")));
    });

    cest::it("fails when a specified field does not match", [user]() {
      EXPECT_THROWS(cest::expect(user).toMatchObject(
          cest::PartialType<User>{}.field(&User::age, 99)));
    });

    cest::it("fails when the first field matches but a later one does not",
             [user]() {
               EXPECT_THROWS(cest::expect(user).toMatchObject(
                   cest::PartialType<User>{}
                       .field(&User::name, std::string("alice"))
                       .field(&User::age, 99)));
             });
  });

  cest::describe(".Not()", []() {
    const User user{"alice", 30, "alice@example.com"};

    cest::it(".Not() passes when a field does not match", [user]() {
      cest::expect(user).Not().toMatchObject(
          cest::PartialType<User>{}.field(&User::age, 99));
    });

    cest::it(".Not() fails when all specified fields match", [user]() {
      EXPECT_THROWS(cest::expect(user).Not().toMatchObject(
          cest::PartialType<User>{}.field(&User::age, 30)));
    });
  });

  cest::describe("error message content", []() {
    const User user{"alice", 30, "alice@example.com"};

    cest::it("error message contains expected and received values on mismatch",
             [user]() {
               bool caught = false;
               try {
                 cest::expect(user).toMatchObject(
                     cest::PartialType<User>{}.field(&User::age, 99));
               } catch (const cest::AssertionError &e) {
                 caught = true;
                 const std::string msg = e.what();
                 cest::expect(msg).toMatch("99"); // expected
                 cest::expect(msg).toMatch("30"); // received
               }
               cest::expect(caught).toBeTruthy();
             });

    cest::it("error message contains toMatchObject", [user]() {
      bool caught = false;
      try {
        cest::expect(user).toMatchObject(
            cest::PartialType<User>{}.field(&User::age, 99));
      } catch (const cest::AssertionError &e) {
        caught = true;
        cest::expect(std::string(e.what())).toMatch("toMatchObject");
      }
      cest::expect(caught).toBeTruthy();
    });

    cest::it(".not. appears in negated assertion message", [user]() {
      bool caught = false;
      try {
        cest::expect(user).Not().toMatchObject(
            cest::PartialType<User>{}.field(&User::age, 30));
      } catch (const cest::AssertionError &e) {
        caught = true;
        cest::expect(std::string(e.what())).toMatch("not");
      }
      cest::expect(caught).toBeTruthy();
    });
  });

  cest::describe("empty matcher", []() {
    const User user{"alice", 30, "alice@example.com"};

    cest::it("passes with zero fields specified", [user]() {
      cest::expect(user).toMatchObject(cest::PartialType<User>{});
    });

    cest::it(".Not() fails with zero fields specified (vacuously matches)",
             [user]() {
               EXPECT_THROWS(cest::expect(user).Not().toMatchObject(
                   cest::PartialType<User>{}));
             });
  });
}
TEST_SUITE("expect: C strings") {
  // Two copies of the same text, at different addresses.
  const std::string text = "abc";

  cest::describe("are compared by content", [text]() {
    cest::it("toBe", [text]() { cest::expect(text.c_str()).toBe("abc"); });
    cest::it("toEqual",
             [text]() { cest::expect(text.c_str()).toEqual("abc"); });
    cest::it("toStrictEqual with a string literal",
             [text]() { cest::expect(text.c_str()).toStrictEqual("abc"); });
    cest::it("two char pointers", [text]() {
      const std::string other = "abc";
      cest::expect(text.c_str()).toBe(other.c_str());
    });
    cest::it("toContain on a vector of char pointers", [text]() {
      const std::vector<const char *> words{"x", text.c_str()};
      cest::expect(words).toContain("abc");
    });
  });

  cest::describe("different text", [text]() {
    cest::it("toBe fails", [text]() {
      EXPECT_THROWS(cest::expect(text.c_str()).toBe("abd"));
    });
    cest::it(".Not().toBe passes",
             [text]() { cest::expect(text.c_str()).Not().toBe("abd"); });
    cest::it(".Not().toBe fails for the same text", [text]() {
      EXPECT_THROWS(cest::expect(text.c_str()).Not().toBe("abc"));
    });
  });

  cest::describe("null pointers", []() {
    const char *none = nullptr;
    cest::it("equal each other", [none]() {
      cest::expect(none).toBe(static_cast<const char *>(nullptr));
    });
    cest::it("equal no string",
             [none]() { EXPECT_THROWS(cest::expect(none).toBe("abc")); });
    cest::it("are printed as nullptr", [none]() {
      std::string message;
      try {
        cest::expect(none).toBe("abc");
      } catch (const cest::AssertionError &e) {
        message = e.what();
      }
      cest::expect(message).toMatch("expect(nullptr)");
    });
  });
}

namespace {
/// Counts its copies, to check that expect() takes lvalues by reference.
struct CopyCounter {
  static inline int Copies = 0;
  int Id = 0;
  explicit CopyCounter(int id) : Id(id) {}
  CopyCounter(const CopyCounter &other) : Id(other.Id) { ++Copies; }
  CopyCounter &operator=(const CopyCounter &) = default;
  bool operator==(const CopyCounter &other) const { return Id == other.Id; }
};
} // namespace

TEST_SUITE("expect: how the value is held") {
  cest::describe("lvalues", []() {
    cest::it("are not copied", []() {
      const CopyCounter value(1);
      CopyCounter::Copies = 0;
      cest::expect(value).toEqual(CopyCounter(1));
      cest::expect(value).Not().toEqual(CopyCounter(2));
      cest::expect(CopyCounter::Copies).toBe(0);
    });
    cest::it("can be move-only", []() {
      auto owned = std::make_unique<int>(7);
      std::unique_ptr<int> empty;
      cest::expect(owned).toBeTruthy();
      cest::expect(owned).Not().toBeFalsy();
      cest::expect(empty).toBe(nullptr);
      cest::expect(*owned).toBe(7);
    });
  });

  cest::describe("rvalues", []() {
    cest::it("small values survive .Not()",
             []() { cest::expect(1 + 1).Not().toBe(3); });
    cest::it("large values survive .Not()", []() {
      cest::expect(std::string(100, 'x')).Not().toHaveLength(3);
      cest::expect(std::vector<int>{1, 2, 3}).Not().toBeEmpty();
    });
    cest::it("can be move-only", []() {
      cest::expect(std::make_unique<int>(3)).toBeTruthy();
      cest::expect(std::make_unique<int>(3)).Not().toBeFalsy();
    });
    cest::it("string literals are stored as char pointers",
             []() { cest::expect("abc").toEqual(std::string("abc")); });
  });
}
