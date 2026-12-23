#ifndef CEST_UTILS_SUITE_HPP
#define CEST_UTILS_SUITE_HPP

/**
 * @file cest/utils/suite.hpp
 * @brief The test tree: one Suite per describe.
 */

#include "cest/utils/test_case.hpp"

#include "cest/types.hpp"

#include <chrono>
#include <string>
#include <vector>

namespace cest {

namespace utils {

/**
 * @brief A `describe` block (or the root of a TEST_SUITE): its tests, its
 * nested describes and its hooks.
 */
struct Suite {
  /// @brief The name given to describe() or TEST_SUITE.
  std::string Name;
  /// @brief The source file of its TEST_SUITE, for reports.
  std::string File;
  /// @brief Its tests, in declaration order.
  std::vector<TestCase> Tests;
  /// @brief Its nested describes, in declaration order.
  std::vector<Suite> Children;
  /// @brief beforeAll hooks: run once before its first test.
  std::vector<Void> BeforeAll;
  /// @brief afterAll hooks: run once after its last test.
  std::vector<Void> AfterAll;
  /// @brief beforeEach hooks: run before each test, nested ones included.
  std::vector<Void> BeforeEach;
  /// @brief afterEach hooks: run after each test, nested ones included.
  std::vector<Void> AfterEach;
  /// @brief `describe.skip`: none of its tests run.
  bool Skipped = false;
  /// @brief `describe.only`: only focused tests and describes run.
  bool Focussed = false;
  /// @brief Whether a test or describe somewhere below it is focused.
  bool HasFocussedDescendant = false;
  /// @brief Whether this is the root of a TEST_SUITE rather than a describe.
  bool IsTestSuiteRoot = false;
  /// @brief Default timeout of its tests and nested describes; 0 = inherited.
  std::chrono::milliseconds Timeout{0};
  /// @brief cest::setTags: inherited by its tests and nested describes.
  std::vector<std::string> Tags{};
};

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_SUITE_HPP