#ifndef CEST_UTILS_TEST_CASE_HPP
#define CEST_UTILS_TEST_CASE_HPP

#include "cest/types.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace cest {

namespace utils {

struct TestCase {
  std::string Name;
  Void Function;
  bool Skipped = false;
  bool Focussed = false;
  /// 0 = use the describe's or the command line's (see cest::setTimeout).
  std::chrono::milliseconds Timeout{0};
  /// Times a failing run is retried; -1 = the command line's (--retries).
  int Retries = -1;
  /// `it.todo`: planned, without a body. Reported as todo, never run.
  bool Todo = false;
  /// `it.failing`: expected to fail. A failure passes it, a pass fails it.
  bool ExpectFail = false;
  /// Its own tags, then (once the run starts) those of its describes.
  std::vector<std::string> Tags{};
  /// Check this test for leaks (CEST_LEAK_DETECTION); empty = the
  /// command line's (--detect-leaks).
  std::optional<bool> DetectLeaks{};
};

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_TEST_CASE_HPP