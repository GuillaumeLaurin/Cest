#define CEST_MAIN
#include "cest.hpp"

TEST_SUITE("fetchcontent example") {
  cest::describe("addition", []() {
    cest::it("adds two numbers", []() { cest::expect(2 + 2).toBe(4); });
  });
}
