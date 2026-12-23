// Not a test itself: tests/CMakeLists.txt runs this binary and checks the
// order of the global hooks it prints on stderr (see the "global_" tests).
#define CEST_MAIN
#include <cest.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

bool GBreakTeardown = false;

struct Database : cest::GlobalFixture {
  std::string State = "constructed";
  void setUp() override {
    State = "ready";
    std::cerr << "@fixture setUp\n";
  }
  void tearDown() override { std::cerr << "@fixture tearDown\n"; }
};

} // namespace

CEST_GLOBAL_SETUP([] { std::cerr << "@setup A\n"; });
CEST_GLOBAL_FIXTURE(Database);
CEST_GLOBAL_SETUP([] { std::cerr << "@setup B\n"; });
CEST_GLOBAL_TEARDOWN([] {
  std::cerr << "@teardown C\n";
  if (GBreakTeardown)
    throw std::runtime_error("cannot stop the server");
});

TEST_SUITE("global fixture") {
  cest::describe("tests", []() {
    cest::beforeAll([]() { std::cerr << "@beforeAll\n"; });
    cest::afterAll([]() { std::cerr << "@afterAll\n"; });

    cest::it("see the fixture set up", []() {
      std::cerr << "@test\n";
      cest::expect(cest::globalFixture<Database>().State)
          .toBe(std::string("ready"));
    });

    cest::it("fails", []() { cest::expect(1).toBe(2); });

    cest::it("breaks the teardown", []() { GBreakTeardown = true; });
  });
}
