// Not a test itself: tests/CMakeLists.txt runs this binary with --filter or
// --isolate and checks how crashes are reported (see "crash_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

// The address comes from a volatile, so the compiler cannot see that it is
// null and turn the store into a trap instruction.
volatile std::uintptr_t GNullAddress = 0;

void dereferenceNull() { *reinterpret_cast<volatile int *>(GNullAddress) = 1; }

} // namespace

TEST_SUITE("crash fixture") {
  cest::describe("ok", []() {
    cest::it("passes", []() { cest::expect(1).toBe(1); });
    cest::it("fails", []() {
      std::puts("some output of the test");
      cest::expect(1).toBe(2);
    });
  });

  cest::describe("crash", []() {
    cest::it("dereferences null", []() { dereferenceNull(); });
    cest::it("aborts", []() { std::abort(); });
  });

  cest::describe("hooks", []() {
    cest::beforeAll([]() { std::abort(); });
    cest::it("never runs", []() {});
  });
}
