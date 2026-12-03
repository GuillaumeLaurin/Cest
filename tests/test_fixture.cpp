#include "cest.hpp"

#include <memory>
#include <string>
#include <vector>

using namespace cest;

namespace {
int Built = 0;
int Destroyed = 0;
int TornDown = 0;
int LiveInstances = 0;

struct Counted {
  explicit Counted(int id) : Id(id) {
    ++Built;
    ++LiveInstances;
  }
  Counted(const Counted &) = delete;
  Counted &operator=(const Counted &) = delete;
  ~Counted() {
    ++Destroyed;
    --LiveInstances;
  }
  int Id;
  std::vector<int> Rows;
};
} // namespace

TEST_SUITE("fixture") {
  describe("a fresh instance per test", [] {
    auto counted = fixture<Counted>([] { return Counted(Built); },
                                    [](Counted &) { ++TornDown; });

    it("is alive inside a test, and non-movable types work", [counted] {
      expect(counted.alive()).toBe(true);
      expect(LiveInstances).toBe(1);
      counted->Rows.push_back(1);
      expect(counted->Rows.size()).toBe(std::size_t(1));
    });

    it("does not see the previous test's state", [counted] {
      expect(counted->Rows.size()).toBe(std::size_t(0));
      counted->Rows.push_back(2);
    });

    it("can be dereferenced and captured by value with [=]",
       [=] { expect((*counted).Rows.empty()).toBe(true); });

    afterAll([] {
      expect(Built).toBe(3);
      expect(Destroyed).toBe(3);
      expect(TornDown).toBe(3);
      expect(LiveInstances).toBe(0);
    });
  });

  describe("failing tests", [] {
    static int Torn = 0;
    auto value = fixture<int>([] { return 7; }, [](int &) { ++Torn; });

    it("tear down even when a later test would fail to run",
       [value] { expect(*value).toBe(7); });

    afterAll([] { expect(Torn).toBe(1); });
  });

  describe("use outside a test", [] {
    auto value = fixture<int>([] { return 1; });
    it("is detected", [value] { expect(value.alive()).toBe(true); });
    afterAll([value] {
      expect(value.alive()).toBe(false);
      expect(Void([&] { (void)value.get(); })).toThrow();
    });
  });

  describe("nesting", [] {
    auto outer = fixture<std::string>([] { return std::string("outer"); });
    describe("inner", [outer] {
      auto inner = fixture<std::string>([] { return std::string("inner"); });
      it("both fixtures are alive", [outer, inner] {
        expect(*outer).toBe(std::string("outer"));
        expect(*inner).toBe(std::string("inner"));
      });
    });
  });
}

// Two suites on one line used to collide on the __LINE__-based symbols.
#define TWO_SUITES_ON_ONE_LINE                                                 \
  TEST_SUITE("same line a") {                                                  \
    it("a", [] { expect(1).toBe(1); });                                        \
  }                                                                            \
  TEST_SUITE("same line b") {                                                  \
    it("b", [] { expect(2).toBe(2); });                                        \
  }
TWO_SUITES_ON_ONE_LINE
