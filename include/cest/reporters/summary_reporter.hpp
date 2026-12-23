#ifndef CEST_REPORTERS_SUMMARY_REPORTER_HPP
#define CEST_REPORTERS_SUMMARY_REPORTER_HPP

#include "cest/reporters/i_reporter.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <chrono>
#include <iomanip>
#include <iostream>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>

namespace cest {

namespace reporters {

/**
 * @brief Prints a single machine-readable line and nothing else:
 *
 *   PASS 42 FAIL 0 SKIP 3 DURATION 1.400s
 *
 * Used by --summary-only. Hook errors are not part of the line; they show up
 * in the exit code (see README, "Exit codes").
 */
class SummaryReporter : public IReporter {
public:
  SummaryReporter() : Out(&std::cout) {}

  /// Write to a given stream (used by tests).
  explicit SummaryReporter(std::ostream &stream) : Out(&stream) {}

  ~SummaryReporter() override = default;

  /// Format the summary line (without the trailing newline).
  static std::string format(int passed, int failed, int skipped,
                            std::chrono::nanoseconds elapsed) {
    return format(passed, failed, skipped, 0, elapsed);
  }

  /// With `TODO n` after `SKIP` when there are it.todo tests.
  static std::string format(int passed, int failed, int skipped, int todo,
                            std::chrono::nanoseconds elapsed) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << "PASS " << passed << " FAIL " << failed << " SKIP " << skipped;
    if (todo > 0)
      os << " TODO " << todo;
    os << " DURATION " << std::fixed << std::setprecision(3)
       << std::chrono::duration<double>(elapsed).count() << "s";
    return os.str();
  }

  void onFocussed() override {}

  void onRunStart(uint64_t /*seed*/, bool /*passed*/) override {
    StartTime = std::chrono::steady_clock::now();
  }

  void onSuiteStart(const utils::Suite & /*suite*/, int /*depth*/) override {}

  void onSuiteEnd(const utils::Suite & /*suite*/, int /*depth*/) override {}

  void onTestPass(const utils::TestCase & /*test*/,
                  std::chrono::nanoseconds /*duration*/) override {}

  void onTestFail(const utils::TestCase & /*test*/, const std::string & /*err*/,
                  std::chrono::nanoseconds /*duration*/) override {}

  void onTestSkip(const utils::TestCase & /*test*/) override {}

  void onTestTodo(const utils::TestCase & /*test*/) override { ++Todo; }

  void onHookError(const utils::Suite & /*suite*/,
                   const std::string & /*hookName*/,
                   const std::string & /*message*/) override {}

  void onRunEnd(int passed, int failed, int skipped) override {
    const auto elapsed = std::chrono::steady_clock::now() - StartTime;
    *Out << format(
                passed, failed, skipped, Todo,
                std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed))
         << std::endl;
  }

private:
  std::ostream *Out;
  std::chrono::steady_clock::time_point StartTime;
  int Todo = 0;
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_SUMMARY_REPORTER_HPP
