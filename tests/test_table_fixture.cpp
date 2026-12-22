// Fixture binary: ConsoleReporter(/*useTable=*/true) draws the bordered
// summary with tabulate, or falls back to the Jest-style summary when Cest is
// built without it. tests/CMakeLists.txt runs it through CheckExitCode.cmake
// and expects one or the other, following CEST_WITH_TABULATE.
#include "cest/core.hpp"

#include <memory>

TEST_SUITE("table fixture") {
  cest::it("passes", []() { cest::expect(1).toBe(1); });
}

int main() {
  auto &runner = cest::Runner::instance();
  runner.addReporter(
      std::make_shared<cest::reporters::ConsoleReporter>(/*useTable=*/true));
  std::cout << "CEST_HAS_TABULATE=" << CEST_HAS_TABULATE << "\n";
  return runner.run();
}
