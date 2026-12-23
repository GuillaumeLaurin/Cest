#ifndef CEST_UTILS_SUITE_HPP
#define CEST_UTILS_SUITE_HPP

#include "cest/utils/test_case.hpp"

#include "cest/types.hpp"

#include <chrono>
#include <string>
#include <vector>

namespace cest {

namespace utils {

struct Suite {
  std::string Name;
  std::string File;
  std::vector<TestCase> Tests;
  std::vector<Suite> Children;
  std::vector<Void> BeforeAll;
  std::vector<Void> AfterAll;
  std::vector<Void> BeforeEach;
  std::vector<Void> AfterEach;
  bool Skipped = false;
  bool Focussed = false;
  bool HasFocussedDescendant = false;
  bool IsTestSuiteRoot = false;
  /// Default timeout of its tests and nested describes; 0 = inherited.
  std::chrono::milliseconds Timeout{0};
  /// cest::setTags: inherited by its tests and nested describes.
  std::vector<std::string> Tags{};
};

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_SUITE_HPP