#define CEST_MAIN
#include <cest.hpp>
#include <mocks.hpp>

#include <string>

TEST_SUITE("installed package") {
  cest::describe("matchers", []() {
    cest::it("compares values", []() {
      cest::expect(1 + 1).toBe(2);
      cest::expect(std::string("cest")).toMatch("es");
    });
  });

  cest::describe("mocks", []() {
    cest::it("records calls", []() {
      cest::MockFn<int(int)> twice;
      twice.mockImplementation([](int x) { return 2 * x; });
      cest::expect(twice(21)).toBe(42);
      cest::expect(twice).toHaveBeenCalledWith(21);
    });
  });
}
