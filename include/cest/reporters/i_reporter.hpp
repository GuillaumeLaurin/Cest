#ifndef CEST_REPORTERS_I_REPORTER_HPP
#define CEST_REPORTERS_I_REPORTER_HPP

/**
 * @file cest/reporters/i_reporter.hpp
 * @brief IReporter: the events a reporter receives during a run.
 */

#include "cest/utils/benchmark.hpp"
#include "cest/utils/snapshot.hpp"
#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <chrono>
#include <string>

namespace cest {

/**
 * @namespace cest::reporters
 * @brief The reporters that print or write the results of a run, and the
 * IReporter interface to write your own.
 */
namespace reporters {

/// @brief The time the beforeAll or afterAll hooks of one suite took, for
/// IReporter::onHookTimed.
struct HookTiming {
  std::string Hook; ///< "beforeAll" or "afterAll".
  std::string Path; ///< The suite's full path: "describe.describe".
  std::string File; ///< The source file of its TEST_SUITE.
  std::chrono::nanoseconds Duration{0}; ///< The hooks' time, together.
};

/**
 * @brief Interface implemented by every reporter.
 *
 * The Runner drives the reporter through a strict sequence of events:
 *
 *     onRunStart
 *       [ onRandomSeed ]                  (when the order is randomized)
 *       [ onFocussed ]                    (only if any test/suite is focussed)
 *       onSuiteStart  (per suite, depth-first, includes the synthetic
 *                      TEST_SUITE wrapper with IsTestSuiteRoot == true)
 *         onTestPass | onTestFail | onTestSkip | onTestTodo | onTestCrash
 *                                                (per test in the suite)
 *         onHookError                            (when a hook throws)
 *         onHookTimed                            (after beforeAll / afterAll)
 *       onSuiteEnd
 *       [ onFiltered ] [ onSnapshots ]
 *     onRunEnd
 *
 * The pure virtual events must be implemented; the others have a default
 * that ignores them (or maps them to a simpler event), so a reporter written
 * for an older version keeps working.
 */
class IReporter {
public:
  virtual ~IReporter() = default;

  /// @brief Called when focus mode is on: some test or describe uses
  /// `.only`, so only those run.
  virtual void onFocussed() = 0;

  /**
   * @brief Called once, before anything else.
   * @param seed The seed of the run's order (see onRandomSeed).
   * @param passed Always true; kept for compatibility.
   */
  virtual void onRunStart(uint64_t seed, bool passed) = 0;

  /**
   * @brief Called right after onRunStart when the run order is randomized.
   *
   * Pass the same value to `--seed=<N>` to replay the order. Not called with
   * `--no-random`. The default implementation ignores the event, so existing
   * reporters keep working.
   *
   * @param seed The seed that gave this order.
   */
  virtual void onRandomSeed(uint64_t seed) { (void)seed; }

  /**
   * @brief Called when a suite starts, before its tests and nested suites.
   * @param suite The suite.
   * @param depth Its nesting level: 0 for a TEST_SUITE root.
   */
  virtual void onSuiteStart(const utils::Suite &suite, int depth) = 0;

  /**
   * @brief Called when a suite ends, after its tests and nested suites.
   * @param suite The suite.
   * @param depth Its nesting level: 0 for a TEST_SUITE root.
   */
  virtual void onSuiteEnd(const utils::Suite &suite, int depth) = 0;

  /**
   * @brief Called when a test passed.
   * @param test The test.
   * @param duration Its time, with its beforeEach and afterEach hooks.
   */
  virtual void onTestPass(const utils::TestCase &test,
                          std::chrono::nanoseconds duration) = 0;

  /**
   * @brief Called when a test failed.
   * @param test The test.
   * @param err The failure message: what failed, and where.
   * @param duration Its time, with its beforeEach and afterEach hooks.
   */
  virtual void onTestFail(const utils::TestCase &test, const std::string &err,
                          std::chrono::nanoseconds duration) = 0;

  /**
   * @brief Called for a test that did not run: `it.skip`, inside a
   * `describe.skip`, or left out by focus mode.
   * @param test The test.
   */
  virtual void onTestSkip(const utils::TestCase &test) = 0;

  /**
   * @brief Called when a test crashed (a signal or an unhandled Windows
   *        exception), in the crashing process or, with --isolate, in the
   *        parent. The default reports it as a failure, "crashed: <crash>".
   * @param test     The test.
   * @param crash    "SIGSEGV (segmentation fault)", "access violation
   *                 (0xC0000005)", ..., possibly followed by the output of the
   *                 isolated child.
   * @param duration Its time until the crash.
   */
  virtual void onTestCrash(const utils::TestCase &test,
                           const std::string &crash,
                           std::chrono::nanoseconds duration) {
    onTestFail(test, "crashed: " + crash, duration);
  }

  /**
   * @brief Called whenever a beforeAll/afterAll/beforeEach/afterEach hook
   *        throws.
   * @param suite     The suite the hook belongs to.
   * @param hookName  One of "beforeAll", "afterAll", "beforeEach",
   *                  "afterEach".
   * @param message   The exception's what(), or "unknown throw".
   */
  virtual void onHookError(const utils::Suite &suite,
                           const std::string &hookName,
                           const std::string &message) = 0;

  /**
   * @brief Called once, just before onRunEnd, when a --filter is active.
   *
   * Tests excluded by the filter are not reported through onTestSkip: they
   * would drown the tests you asked for. They are only counted here. The
   * default implementation ignores the event, so existing reporters keep
   * working.
   *
   * @param excluded Number of tests removed by the filter.
   */
  virtual void onFiltered(int excluded) { (void)excluded; }

  /**
   * @brief Called instead of onTestSkip for an `it.todo` test. Reporters
   *        that do not override it see a skipped test.
   * @param test The planned test.
   */
  virtual void onTestTodo(const utils::TestCase &test) { onTestSkip(test); }

  /**
   * @brief Called just before onTestPass for a test that passed only when
   *        retried (--retries): it is flaky.
   *
   * @param test         The test.
   * @param attempts     The runs it took, 2 or more.
   * @param firstFailure The failure of its first run.
   */
  virtual void onTestRetried(const utils::TestCase &test, int attempts,
                             const std::string &firstFailure) {
    (void)test;
    (void)attempts;
    (void)firstFailure;
  }

  /**
   * @brief Called once, just before onRunEnd: what the snapshots of the
   *        run did (toMatchSnapshot).
   * @param summary Counts of passed, failed, written, updated, obsolete and
   *        removed snapshots.
   */
  virtual void onSnapshots(const utils::SnapshotSummary &summary) {
    (void)summary;
  }

  /**
   * @brief Called for each cest::bench, while its test runs: measured with
   *        --benchmark, else with `result.Skipped` set.
   * @param result The benchmark and its statistics.
   */
  virtual void onBenchmark(const utils::BenchmarkResult &result) {
    (void)result;
  }

  /**
   * @brief Called after the beforeAll (or afterAll) hooks of one suite ran,
   *        with the time they took together. Suites without such hooks
   *        give no call. With --isolate and -j, the child processes run the
   *        hooks, so one suite can give several calls.
   * @param timing Which hooks, of which suite, and their time.
   */
  virtual void onHookTimed(const HookTiming &timing) { (void)timing; }

  /**
   * @brief Called once, at the end of the run.
   * @param passed The tests that passed.
   * @param failed The tests that failed (crashes included).
   * @param skipped The tests that did not run (todos included).
   */
  virtual void onRunEnd(int passed, int failed, int skipped) = 0;
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_I_REPORTER_HPP