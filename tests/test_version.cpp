// version.hpp is generated from the version given to project(): its macros
// must say the same. CMake passes that version as CEST_TEST_PROJECT_VERSION.
#include "cest/core.hpp"
#include "version.hpp"

#include <string>

TEST_SUITE(Version) {
  cest::describe("version.hpp", []() {
    cest::it("matches the project() version", []() {
      cest::expect(std::string(CEST_VERSION_STR))
          .toBe(std::string(CEST_TEST_PROJECT_VERSION));
    });

    cest::it("splits it into numbers", []() {
      const std::string joined = std::to_string(CEST_VERSION_MAJOR) + "." +
                                 std::to_string(CEST_VERSION_MINOR) + "." +
                                 std::to_string(CEST_VERSION_BUGFIX);
      cest::expect(joined).toBe(std::string(CEST_TEST_PROJECT_VERSION));
    });

    cest::it("orders versions with CEST_VERSION_CHECK", []() {
      cest::expect(CEST_VERSION_HEX)
          .toBe(CEST_VERSION_CHECK(CEST_VERSION_MAJOR, CEST_VERSION_MINOR,
                                   CEST_VERSION_BUGFIX));
      cest::expect(CEST_VERSION_HEX > CEST_VERSION_CHECK(0, 9, 9)).toBe(true);
      cest::expect(CEST_VERSION)
          .toBe(CEST_VERSION_MAJOR * 10000 + CEST_VERSION_MINOR * 100 +
                CEST_VERSION_BUGFIX);
    });

    cest::it("prefixes CEST_VERSION_STR_2 with v", []() {
      cest::expect(std::string(CEST_VERSION_STR_2))
          .toBe("v" + std::string(CEST_VERSION_STR));
    });
  });
}
