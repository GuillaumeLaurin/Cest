// Second translation unit, without CEST_MAIN: no duplicate symbols.
#include "cest/cest.hpp"

int twice(int x) { return 2 * x; }

TEST_SUITE("single header, second file") {
  cest::it("registers tests too", []() { cest::expect(twice(2)).toBe(4); });
}
