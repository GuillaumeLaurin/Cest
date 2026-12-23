// Built against single_include/cest/cest.hpp alone (no include/ directory):
// the single header must compile on its own, with and without CEST_MAIN, in
// two translation units of one binary.
#define CEST_MAIN
#include "cest/cest.hpp"

#include <string>

int twice(int x);

TEST_SUITE("single header") {
  cest::describe("core", []() {
    cest::it("runs expectations", []() {
      cest::expect(twice(21)).toBe(42);
      cest::expect(std::string("cest")).toContain('e');
    });
  });

  cest::describe("mocks", []() {
    cest::it("records calls", []() {
      cest::MockFn<int(int)> mock;
      mock.mockReturnValue(7);
      cest::expect(mock(1)).toBe(7);
      cest::expect(mock).toHaveBeenCalledWith(1);
    });
  });

  cest::describe("version", []() {
    cest::it("is the project() version", []() {
      cest::expect(std::string(CEST_VERSION_STR))
          .toBe(std::string(CEST_TEST_PROJECT_VERSION));
    });
  });
}
