#define CEST_MAIN
#include "cest/core.hpp"

#include <cstdlib>

TEST_SUITE("exit fixture") {
  cest::describe("exit", []() {
    cest::it("passes", []() {});
    cest::it("calls exit", []() { std::exit(0); });
    cest::it("comes after", []() {});
  });

  cest::describe("hook", []() {
    cest::beforeAll([]() { std::exit(0); });
    cest::it("never runs", []() {});
  });

#if !defined(__APPLE__) // It has no quick_exit.
  cest::describe("quick", []() {
    cest::it("calls quick_exit", []() { std::quick_exit(0); });
  });
#endif
}