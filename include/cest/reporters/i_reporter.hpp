#ifndef CEST_REPORTERS_I_REPORTER_HPP
#define CEST_REPORTERS_I_REPORTER_HPP

#include "cest/utils/benchmark.hpp"
#include "cest/utils/snapshot.hpp"
#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <chrono>
#include <string>

namespace cest {

namespace reporters {

/**
 * @brief Interface implemented by every reporter.
 *
 * The Runner drives the reporter through a strict sequence of events:
 *
 *   onRunStart
 *     [ onFocussed ]                    (only if any test/suite is focussed)
 *     onSuiteStart  (per suite, depth-first, includes the synthetic
 *                    TEST_SUITE wrapper with IsTestSuiteRoot == true)
 *       onTestPass | onTestFail | onTestSkip   (per test in the suite)
 *       onHookError                            (when a hook throws)
 *     onSuiteEnd
 *   onRunEnd
 */
class IReporter {
public:
  virtual ~IReporter() = default;

  virtual void onFocussed() = 0;

  virtual void onRunStart(uint64_t seed, bool passed) = 0;

  /**
   * @brief Called right after onRunStart when the run order is randomized.
   *
   * Pass the same value to `--seed=<N>` to replay the order. Not called with
   * `--no-random`. The default implementation ignores the event, so existing
   * reporters keep working.
   */
  virtual void onRandomSeed(uint64_t seed) { (void)seed; }

  virtual void onSuiteStart(const utils::Suite &suite, int depth) = 0;

  virtual void onSuiteEnd(const utils::Suite &suite, int depth) = 0;

  virtual void onTestPass(const utils::TestCase &test,
                          std::chrono::nanoseconds duration) = 0;

  virtual void onTestFail(const utils::TestCase &test, const std::string &err,
                          std::chrono::nanoseconds duration) = 0;

  virtual void onTestSkip(const utils::TestCase &test) = 0;

  /**
   * @brief Called when a test crashed (a signal or an unhandled Windows
   *        exception), in the crashing process or, with --isolate, in the
   *        parent. The default reports it as a failure, "crashed: <crash>".
   * @param crash  "SIGSEGV (segmentation fault)", "access violation
   *               (0xC0000005)", ..., possibly followed by the output of the
   *               isolated child.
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
   * @brief Called once, just before onRunEnd: what the snapshots of the
   *        run did (toMatchSnapshot).
   */
  /**
   * @brief Called instead of onTestSkip for an `it.todo` test. Reporters
   *        that do not override it see a skipped test.
   */
  virtual void onTestTodo(const utils::TestCase &test) { onTestSkip(test); }

  /**
   * @brief Called just before onTestPass for a test that passed only when
   *        retried (--retries): it is flaky.
   *
   * @param attempts     The runs it took, 2 or more.
   * @param firstFailure The failure of its first run.
   */
  virtual void onTestRetried(const utils::TestCase &test, int attempts,
                             const std::string &firstFailure) {
    (void)test;
    (void)attempts;
    (void)firstFailure;
  }

  virtual void onSnapshots(const utils::SnapshotSummary &summary) {
    (void)summary;
  }

  /**
   * @brief Called for each cest::bench, while its test runs: measured with
   *        --benchmark, else with `result.Skipped` set.
   */
  virtual void onBenchmark(const utils::BenchmarkResult &result) {
    (void)result;
  }

  virtual void onRunEnd(int passed, int failed, int skipped) = 0;
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_I_REPORTER_HPP