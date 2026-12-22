// Soft expectations: softExpect and cest::soft record a failure and let
// the test go on. The tests here take the recorded failures back, so that
// they pass; test_soft_fixture.cpp checks how a run reports them.
#include "cest/core.hpp"
#include "cest/mocks/mock.hpp"

#include <string>
#include <vector>

namespace {

/// The messages recorded so far, which are then forgotten.
std::vector<std::string> takeSoftFailures() {
  std::vector<std::string> out;
  for (const auto &f : cest::detail::softState().Failures)
    out.push_back(f.Message);
  cest::detail::softState().Failures.clear();
  return out;
}

int helperChecks(int value) {
  cest::expect(value).toBe(1); // soft inside cest::soft
  return value;
}

} // namespace

TEST_SUITE("soft expectations") {
  cest::describe("softExpect", []() {
    cest::it("records a failure and goes on", []() {
      cest::softExpect(1).toBe(2);
      cest::softExpect(std::string("a")).toBe(std::string("b"));
      bool reached = true;
      const auto failures = takeSoftFailures();
      cest::expect(reached).toBe(true);
      cest::expect(failures.size()).toBe(std::size_t{2});
      cest::expect(failures[0]).toBe(std::string("expect(1).toBe(2)"));
    });

    cest::it("records nothing when it passes", []() {
      cest::softExpect(3).toBe(3);
      cest::softExpect(3).Not().toBe(4);
      cest::expect(takeSoftFailures().empty()).toBe(true);
    });

    cest::it("keeps its location", []() {
      cest::softExpect(1).toBe(2);
      const auto &failures = cest::detail::softState().Failures;
      cest::expect(failures.size()).toBe(std::size_t{1});
      const bool located = cest::detail::hasLocation(failures[0].Where);
      takeSoftFailures();
      cest::expect(located || !cest::detail::hasLocation(
                                  cest::detail::SourceLocation::current()))
          .toBe(true);
    });

    cest::it("stays soft through Not()", []() {
      cest::softExpect(1).Not().toBe(1);
      cest::expect(takeSoftFailures().size()).toBe(std::size_t{1});
    });

    cest::it("works with exceptions, mocks and custom matchers", []() {
      cest::softExpect(cest::Void([] {})).toThrow();
      cest::MockFn<void(int)> fn;
      cest::softExpect(fn).toHaveBeenCalled();
      cest::softExpect(fn).toHaveBeenNthCalledWith(0, 1);
      cest::softExpect(std::vector<int>{1}).toContain(2);
      cest::expect(takeSoftFailures().size()).toBe(std::size_t{4});
    });
  });

  cest::describe("cest::soft", []() {
    cest::it("makes every expectation inside soft, helpers too", []() {
      cest::soft([] {
        cest::expect(1).toBe(2);
        helperChecks(5);
        cest::expect(3).toBe(3);
      });
      cest::expect(takeSoftFailures().size()).toBe(std::size_t{2});
    });

    cest::it("ends with its block", []() {
      cest::soft([] {});
      cest::expect(cest::detail::softState().Depth).toBe(0);
      bool threw = false;
      try {
        cest::expect(1).toBe(2);
      } catch (const cest::AssertionError &) {
        threw = true;
      }
      cest::expect(threw).toBe(true);
    });

    cest::it("ends with its block when the block throws", []() {
      try {
        cest::soft([] { throw std::runtime_error("boom"); });
      } catch (const std::runtime_error &) {
      }
      cest::expect(cest::detail::softState().Depth).toBe(0);
    });
  });
}
