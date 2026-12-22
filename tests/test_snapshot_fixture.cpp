// Not a test itself: tests/CheckSnapshots.cmake runs this binary in a
// scratch directory (--snapshot-dir) and checks how snapshots are
// written, matched, updated and found obsolete. CEST_FIXTURE_VALUE changes
// one snapshotted value; CEST_FIXTURE_EXTRA adds a test.
#define CEST_MAIN
#include <cest.hpp>

#include <string>
#include <vector>

namespace {

std::string fixtureValue() {
  return cest::cli::detail::environment("CEST_FIXTURE_VALUE").value_or("v1");
}

} // namespace

TEST_SUITE("snapshot fixture") {
  cest::describe("invoice", []() {
    cest::it("renders", []() {
      cest::expect("Total: " + fixtureValue()).toMatchSnapshot();
    });

    cest::it("names its snapshots", []() {
      cest::expect(42).toMatchSnapshot("answer");
      cest::expect(std::vector<int>{1, 2}).toMatchSnapshot();
    });

    cest::it("keeps several lines", []() {
      cest::expect(std::string("line 1\n\nline 3\n")).toMatchSnapshot();
    });
  });

  if (cest::cli::detail::environment("CEST_FIXTURE_EXTRA")) {
    cest::describe("extra", []() {
      cest::it("comes and goes",
               []() { cest::expect(std::string("extra")).toMatchSnapshot(); });
    });
  }
}
