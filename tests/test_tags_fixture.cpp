// Not a test itself: tests/CMakeLists.txt runs this binary with --tag,
// --exclude-tag and --exclude (see the "tags_" tests), and registers its
// tests with cest_discover_tests to check that tags become CTest labels.
#define CEST_MAIN
#include <cest.hpp>

TEST_SUITE("tags fixture") {
  cest::setTags({"fixture"});

  cest::describe("parser", []() {
    cest::it("reads numbers", []() { cest::expect(1).toBe(1); });
    cest::it("reads big files", []() { cest::expect(2).toBe(2); },
             {.Tags = {"slow"}});

    cest::describe("legacy", []() {
      cest::setTags({"legacy"});
      cest::it("reads old files", []() { cest::expect(3).toBe(3); });
    });
  });

  cest::describe("network", []() {
    cest::setTags({"network", "slow"});
    cest::it("downloads", []() { cest::expect(4).toBe(4); });
    cest::it("uploads", []() { cest::expect(5).toBe(5); }, {.Tags = {"slow"}});
  });
}
