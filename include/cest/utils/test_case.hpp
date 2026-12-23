#ifndef CEST_UTILS_TEST_CASE_HPP
#define CEST_UTILS_TEST_CASE_HPP

/**
 * @file cest/utils/test_case.hpp
 * @brief One test and its options.
 */

#include "cest/types.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace cest {

namespace utils {

/// @brief One `it` / `test`: its name, its body and its options.
struct TestCase {
  /// @brief The name given to it().
  std::string Name;
  /// @brief The test body.
  Void Function;
  /// @brief `it.skip`: reported as skipped, never run.
  bool Skipped = false;
  /// @brief `it.only`: only focused tests run.
  bool Focussed = false;
  /// @brief Its timeout; 0 = use the describe's or the command line's (see
  /// cest::setTimeout).
  std::chrono::milliseconds Timeout{0};
  /// @brief Times a failing run is retried; -1 = the command line's
  /// (--retries).
  int Retries = -1;
  /// @brief `it.todo`: planned, without a body. Reported as todo, never run.
  bool Todo = false;
  /// @brief `it.failing`: expected to fail. A failure passes it, a pass fails
  /// it.
  bool ExpectFail = false;
  /// @brief Its own tags, then (once the run starts) those of its describes.
  std::vector<std::string> Tags{};
  /// @brief Check this test for leaks (CEST_LEAK_DETECTION); empty = the
  /// command line's (--detect-leaks).
  std::optional<bool> DetectLeaks{};
};

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_TEST_CASE_HPP