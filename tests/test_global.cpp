// cest::globalFixture<T>() outside a registered, set-up fixture. The
// global hooks themselves are checked by test_global_fixture.cpp and
// test_global_fail_fixture.cpp (the "global_" tests).
#include "cest/core.hpp"

#include <stdexcept>
#include <string>

namespace {

struct NeverRegistered : cest::GlobalFixture {};

} // namespace

TEST_SUITE("global fixtures") {
  cest::it("globalFixture throws for a fixture that is not set up", []() {
    std::string message;
    try {
      (void)cest::globalFixture<NeverRegistered>();
    } catch (const std::logic_error &e) {
      message = e.what();
    }
    cest::expect(message).toMatch("the fixture is not set up");
  });

  cest::it("a GlobalFixture does nothing by default", []() {
    NeverRegistered fixture;
    fixture.setUp();
    fixture.tearDown();
    cest::expect(true).toBe(true);
  });
}
