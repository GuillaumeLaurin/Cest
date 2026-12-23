// Not a test itself: a global setup that throws (see the "global_" tests
// in tests/CMakeLists.txt).
#define CEST_MAIN
#include <cest.hpp>

#include <iostream>
#include <stdexcept>

namespace {

struct Server : cest::GlobalFixture {
  void setUp() override { std::cerr << "@fixture setUp\n"; }
  void tearDown() override { std::cerr << "@fixture tearDown\n"; }
};

} // namespace

CEST_GLOBAL_FIXTURE(Server);
CEST_GLOBAL_SETUP([] { throw std::runtime_error("no database"); });
CEST_GLOBAL_TEARDOWN([] { std::cerr << "@late teardown\n"; });

TEST_SUITE("global fail fixture") {
  cest::it("never runs", []() { std::cerr << "@test\n"; });
}
