#ifndef CEST_CORE_RUNNER_HPP
#define CEST_CORE_RUNNER_HPP

/**
 * @file cest/core/runner.hpp
 * @brief cest::Runner: registers the suites, tests and hooks, then runs them.
 * Also defines the functions that expect.hpp and async.hpp declare because
 * they need the Runner.
 */

#include "cest/cli.hpp"
#include "cest/core/async.hpp"
#include "cest/core/child_protocol.hpp"
#include "cest/core/expect.hpp"
#include "cest/core/failure.hpp"
#include "cest/core/global_hooks.hpp"
#include "cest/core/leak_window.hpp"
#include "cest/reporters/console_reporter.hpp"
#include "cest/reporters/github_reporter.hpp"
#include "cest/reporters/i_reporter.hpp"
#include "cest/reporters/json_reporter.hpp"
#include "cest/reporters/junit_reporter.hpp"
#include "cest/reporters/summary_reporter.hpp"
#include "cest/reporters/tap_reporter.hpp"
#include "cest/types.hpp"
#include "cest/utils/benchmark.hpp"
#include "cest/utils/colors.hpp"
#include "cest/utils/coverage_flush.hpp"
#include "cest/utils/crash_handler.hpp"
#include "cest/utils/diff.hpp"
#include "cest/utils/failure_cache.hpp"
#include "cest/utils/ordering.hpp"
#include "cest/utils/process.hpp"
#include "cest/utils/snapshot.hpp"
#include "cest/utils/source_location.hpp"
#include "cest/utils/suite.hpp"
#include "cest/utils/test_case.hpp"
#include "cest/utils/test_path.hpp"
#include "cest/utils/windows.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cest {

/**
 * @brief Registers the suites, tests and hooks, then runs them: filters,
 * order, retries, timeouts, isolation, workers, and the reporters.
 *
 * One instance per program (instance()). describe, it, the hooks and
 * main() use it; a test rarely needs it.
 */
class Runner {
public:
  /// @brief The runner of the program.
  /// @return A reference to it.
  static Runner &instance() {
    static Runner r;
    return r;
  }

  /// @brief Adds a reporter; every reporter receives every event.
  /// @param reporter The reporter.
  void addReporter(std::shared_ptr<reporters::IReporter> reporter) {
    Reporters.push_back(std::move(reporter));
  }

  /// @brief Removes every reporter.
  void clearReporters() { Reporters.clear(); }

  /// @brief Opens a describe block: what follows is registered in it.
  /// @param name The block's name.
  void beginDescribe(const std::string &name) {
    requireRegistration("describe()");
    utils::Suite s;
    s.Name = name;
    s.Skipped = currentSuite().Skipped;
    s.Focussed = currentSuite().Focussed;
    Stack.push_back(std::move(s));
  }

  /// @brief Skips the open describe block (describe.skip).
  void skipSuite() { currentSuite().Skipped = true; }

  /// @brief Focuses the open describe block (describe.only).
  void focusSuite() { currentSuite().Focussed = true; }

  /// @brief Closes the open describe block.
  void endDescribe() {
    utils::Suite s = std::move(Stack.back());
    Stack.pop_back();
    currentSuite().Children.push_back(std::move(s));
  }

  /**
   * @brief Start registering the body of a TEST_SUITE.
   *
   * @param file Source file of the suite (`__FILE__`).
   * @param name The argument given to TEST_SUITE, as written in the source:
   *             `"My suite"` (quotes included) or `MySuite`. Only used to
   *             detect a name reused within one file.
   */
  void beginTestSuiteFile(const std::string &file,
                          const std::string &name = std::string()) {
    // The file's wrapper is the current suite for the whole TEST_SUITE body,
    // so an `it` or a hook written directly in it (outside any `describe`)
    // belongs to this file instead of the global Root.
    utils::Suite wrapper;
    wrapper.File = file;
    wrapper.IsTestSuiteRoot = true;
    Stack.push_back(std::move(wrapper));

    if (name.empty())
      return;
    const std::string display = unquote(name);
    if (!SeenSuiteNames.insert(file + '\n' + display).second) {
      DuplicateSuiteWarnings.push_back("TEST_SUITE(" + name +
                                       ") is defined "
                                       "more than once in " +
                                       file + "; the tests of both are merged");
    }
  }

  /// @brief Ends the body of a TEST_SUITE. Several TEST_SUITEs of one file
  /// are merged.
  void endTestSuiteFile() {
    utils::Suite wrapper = std::move(Stack.back());
    Stack.pop_back();

    utils::Suite *existing = nullptr;
    for (auto &child : Root.Children) {
      if (child.IsTestSuiteRoot && child.File == wrapper.File) {
        existing = &child;
        break;
      }
    }

    if (existing == nullptr) {
      Root.Children.push_back(std::move(wrapper));
      return;
    }

    // Several TEST_SUITEs in one file share one wrapper.
    auto append = [](auto &into, auto &from) {
      for (auto &item : from)
        into.push_back(std::move(item));
    };
    append(existing->Tests, wrapper.Tests);
    append(existing->Children, wrapper.Children);
    append(existing->BeforeAll, wrapper.BeforeAll);
    append(existing->AfterAll, wrapper.AfterAll);
    append(existing->BeforeEach, wrapper.BeforeEach);
    append(existing->AfterEach, wrapper.AfterEach);
  }

  /// @brief Registers a test (it) in the open describe block.
  /// @param name The test's name.
  /// @param function Its body.
  void addTest(const std::string &name, Void function) {
    requireRegistration("it()");
    warnIfDuplicateTest(name);
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped});
  }

  /// @brief Registers a skipped test (it.skip).
  /// @param name The test's name.
  /// @param function Its body, not run.
  void skipTest(const std::string &name, Void function) {
    requireRegistration("it()");
    warnIfDuplicateTest(name);
    currentSuite().Tests.push_back({name, function, true});
  }

  /// @brief Registers a focused test (it.only).
  /// @param name The test's name.
  /// @param function Its body.
  void focusTest(const std::string &name, Void function) {
    requireRegistration("it()");
    warnIfDuplicateTest(name);
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped, true});
  }

  /// @brief it.todo: a planned test, without a body.
  /// @param name The test's name.
  void todoTest(const std::string &name) {
    addTest(name, [] {});
    currentSuite().Tests.back().Todo = true;
  }

  /// @brief it.failing: the last test registered is expected to fail.
  void expectLastTestToFail() { currentSuite().Tests.back().ExpectFail = true; }

  /// @brief Registers a beforeAll hook in the open describe block.
  /// @param function The hook.
  void addBeforeAll(Void function) {
    requireRegistration("beforeAll()");
    currentSuite().BeforeAll.push_back(function);
  }

  /// @brief Registers a afterAll hook in the open describe block.
  /// @param function The hook.
  void addAfterAll(Void function) {
    requireRegistration("afterAll()");
    currentSuite().AfterAll.push_back(function);
  }

  /// @brief Registers a beforeEach hook in the open describe block.
  /// @param function The hook.
  void addBeforeEach(Void function) {
    requireRegistration("beforeEach()");
    currentSuite().BeforeEach.push_back(function);
  }

  /// @brief Registers a afterEach hook in the open describe block.
  /// @param function The hook.
  void addAfterEach(Void function) {
    requireRegistration("afterEach()");
    currentSuite().AfterEach.push_back(function);
  }

  /**
   * @brief Only run the tests whose full path matches `pattern`.
   *
   * The full path is the dotted list of enclosing `describe` names followed
   * by the test name ("outer.inner.my test"). Matching is a plain substring
   * search, or std::regex_search when `useRegex` is set. The filter is
   * applied before focus (`.only`) is resolved. Tests it excludes are not
   * reported; they are counted and passed to Reporter::onFiltered.
   *
   * @param pattern The text or regex to find in the path; empty: no filter.
   * @param useRegex Whether `pattern` is a regex.
   * @throws std::regex_error if `useRegex` is set and `pattern` is invalid.
   */
  void setFilter(const std::string &pattern, bool useRegex = false) {
    FilterPattern = pattern;
    FilterIsRegex = useRegex;
    FilterRegex = useRegex ? std::regex(pattern) : std::regex();
  }

  /**
   * @brief Run only the tests of shard `index` (1-based) out of `total`.
   *
   * A test belongs to the shard `fnv1a(path) % total + 1`, so it stays on
   * its shard when other tests are added. Applied after the filter, before
   * ordering and focus.
   *
   * @param index The shard to run.
   * @param total The number of shards; 0 turns sharding off.
   */
  void setShard(std::uint64_t index, std::uint64_t total) {
    ShardIndex = index;
    ShardTotal = total;
  }

  /// @brief The shard (1-based) of a test path out of `total`.
  /// @param path The test's full path.
  /// @param total The number of shards; not 0.
  /// @return Its shard.
  static std::uint64_t shardOf(const std::string &path, std::uint64_t total) {
    std::uint64_t hash = 14695981039346656037ULL; // FNV-1a, 64 bits
    for (const char c : path) {
      hash ^= static_cast<unsigned char>(c);
      hash *= 1099511628211ULL;
    }
    return hash % total + 1;
  }

  /**
   * @brief Run only the test whose full path is exactly `path`.
   *
   * Unlike setFilter, nothing in `path` is special: names may contain `.`,
   * `(`, `[` or spaces. Every test with that path runs (two tests can share
   * one). Tests it excludes are counted like filtered ones.
   *
   * @param path The full path; empty: every test.
   */
  void setExactTest(const std::string &path) { ExactPath = path; }

  /// One test that would run, as listTests() reports it.
  struct ListedTest {
    std::string Path;                ///< Full path: "describe.describe.it".
    std::string File;                ///< Source file of its TEST_SUITE.
    bool Skipped = false;            ///< `.skip`, or inside a skipped describe.
    bool Focused = false;            ///< Selected by focus mode (`.only`).
    bool Todo = false;               ///< `it.todo`.
    bool Failing = false;            ///< `it.failing`.
    std::vector<std::string> Tags{}; ///< Its own and inherited tags.
  };

  /**
   * @brief The tests that run() would report, in registration order, after
   *        the filter, setExactTest, focus (`.only`) and `.skip` are applied.
   *        Runs nothing: no test, no hook.
   * @return The tests, in registration order.
   */
  std::vector<ListedTest> listTests() {
    HasFocus = false;
    bool filtering = false;
    int excluded = 0;
    narrowTree(std::set<std::string>(), filtering, excluded);
    dryRun(Root);
    std::vector<ListedTest> tests;
    collectTests(Root, "", "", tests);
    return tests;
  }

  /// Print listTests() as one path per line (its tags after it, in
  /// brackets), or as JSON.
  /// @param os Where to print.
  /// @param tests From listTests().
  /// @param format Text or JSON.
  static void printTests(std::ostream &os, const std::vector<ListedTest> &tests,
                         cli::ListFormat format) {
    if (format != cli::ListFormat::Json) {
      for (const auto &t : tests) {
        os << t.Path;
        for (std::size_t j = 0; j < t.Tags.size(); ++j)
          os << (j == 0 ? "  [" : ", ") << t.Tags[j];
        os << (t.Tags.empty() ? "\n" : "]\n");
      }
      return;
    }
    os << "{\"tests\": [";
    for (std::size_t i = 0; i < tests.size(); ++i) {
      const auto &t = tests[i];
      os << (i == 0 ? "\n" : ",\n") << "  {\"path\": \""
         << detail::jsonEscape(t.Path) << "\", \"file\": \""
         << detail::jsonEscape(t.File)
         << "\", \"skipped\": " << (t.Skipped ? "true" : "false")
         << ", \"focused\": " << (t.Focused ? "true" : "false")
         << ", \"todo\": " << (t.Todo ? "true" : "false")
         << ", \"failing\": " << (t.Failing ? "true" : "false")
         << ", \"tags\": [";
      for (std::size_t j = 0; j < t.Tags.size(); ++j)
        os << (j == 0 ? "\"" : ", \"") << detail::jsonEscape(t.Tags[j]) << '"';
      os << "]}";
    }
    os << (tests.empty() ? "" : "\n") << "]}\n";
  }

  /**
   * @brief Shuffle the order of sibling tests, sibling describe blocks and
   *        hooks of the same kind. The same seed gives the same order.
   *
   * Hooks keep their meaning: beforeAll / afterAll / beforeEach / afterEach
   * still wrap the tests they belong to, only the order *among hooks of the
   * same kind in one suite* changes. Off by default when you call run()
   * yourself; run(argc, argv) turns it on unless `--no-random` is passed.
   *
   * @param enabled Whether to shuffle.
   * @param seed Seed to use. Without one, a fresh seed is generated and
   *             reported through Reporter::onRandomSeed.
   */
  void setRandomOrder(bool enabled,
                      std::optional<std::uint64_t> seed = std::nullopt) {
    RandomOrder = enabled;
    RandomSeed = seed;
  }

  /**
   * @brief Remember which tests failed in `directory`, and optionally run
   *        them first.
   *
   * After every run the failures are written to
   * `<directory>/last-failures.txt`. With `failedFirst`, tests that failed
   * last time run before the others (at every level of the describe tree, so
   * hooks keep wrapping their own tests). With `failedOnly`, only those
   * tests run.
   *
   * @param directory Where the cache is kept (`--cache-path`).
   * @param failedFirst `--failed-first`.
   * @param failedOnly `--failed-first-only`.
   */
  void setFailureCache(const std::string &directory, bool failedFirst = false,
                       bool failedOnly = false) {
    UseCache = true;
    CacheDirectory = directory;
    FailedFirst = failedFirst || failedOnly;
    FailedOnly = failedOnly;
  }

  /// Exit codes returned by run().
  enum ExitCode : int {
    ExitOk = 0,         ///< Every test passed.
    ExitTestFailed = 1, ///< At least one test failed.
    ExitNothingRan = 2, ///< Bad command line, or the filter matched nothing.
    ExitHookThrew = 3,  ///< A hook threw and no test failed.
    ExitCrashed = 4,    ///< A test or hook crashed (signal, exception).
  };

  /// Run every test in its own child process (`--isolate`): the binary is
  /// run again with `--exact=<path>`, so a crash fails that test only.
  /// @param isolate Whether to isolate.
  void setIsolate(bool isolate) { Isolate = isolate; }

  /// @brief -u: rewrite mismatching snapshots and remove obsolete ones.
  /// @param update Whether to update.
  void setUpdateSnapshots(bool update) { UpdateSnapshots = update; }

  /// @brief --ci: a missing snapshot fails instead of being written.
  /// @param ci Whether new snapshots fail.
  void setSnapshotCi(bool ci) { SnapshotCi = ci; }

  /// @brief See detail::matchSnapshot.
  /// @param value The printed value.
  /// @param name The snapshot's name; empty numbers it.
  /// @param where The `expect()` call.
  /// @return The details of a failure, or nothing.
  std::optional<std::string>
  matchSnapshot(const std::string &value, const std::string &name,
                const detail::SourceLocation &where) {
    if (CurrentTest == nullptr)
      return std::string("toMatchSnapshot() only works inside a test");
    std::string source = where.file_name();
    if (source.empty() && !FileStack.empty())
      source = FileStack.back();
    if (source.empty())
      return std::string("toMatchSnapshot() could not tell the test's "
                         "source file");
    const std::string file =
        utils::snapshotPathFor(source, SnapshotDirectory).generic_string();
    const utils::SnapshotKey key{
        CurrentTestPath,
        name.empty() ? std::to_string(++SnapshotCounter) : name};
    SnapshotFileState &state = snapshotFile(file);
    if (!state.Error.empty())
      return "cannot read the snapshots: " + state.Error;

    std::string status;
    std::optional<std::string> failure;
    const auto found = state.Entries.find(key);
    const std::string described =
        "snapshot \"" + key.second + "\" of \"" + key.first + "\"";
    if (found != state.Entries.end() && found->second == value) {
      status = "passed";
    } else if (found != state.Entries.end()) {
      if (UpdateSnapshots) {
        status = "updated";
      } else {
        status = "failed";
        std::string details =
            described + " does not match " + file + "\n  - snapshot: " +
            detail::truncateValue(detail::escapeForDiff(found->second), 200) +
            "\n  + received: " +
            detail::truncateValue(detail::escapeForDiff(value), 200);
        const std::string diff = detail::stringDiff(value, found->second);
        if (!diff.empty())
          details += "\n  " + diff;
        failure = details + "\n  --update-snapshots (-u) rewrites it";
      }
    } else if (SnapshotCi && !UpdateSnapshots) {
      status = "failed";
      failure = described + " is not in " + file +
                "; with --ci, new snapshots are not written";
    } else {
      status = "written";
    }

    applySnapshot(status, file, key, value);
    if (IsolatedChild) {
      const char separator = '\x1f';
      std::cout << detail::childMarker("snapshot", status + separator + file +
                                                       separator + key.first +
                                                       separator + key.second +
                                                       separator + value)
                << std::flush;
    }
    return failure;
  }

  /// @brief -j: run the tests in `jobs` worker processes (1 = in this
  /// process).
  /// @param jobs The number of workers.
  void setJobs(long long jobs) { Jobs = jobs < 1 ? 1 : jobs; }

  /// @brief The running test, for death tests, benchmarks and forAll.
  /// @return Its full path; empty outside a test.
  const std::string &currentTestPath() const { return CurrentTestPath; }

  /// @brief --benchmark: run the cest::bench measurements (skipped
  /// otherwise).
  /// @param enabled Whether to measure.
  /// @param samples Samples per benchmark (`--benchmark-samples`).
  void setBenchmarks(bool enabled, int samples = 100) {
    Benchmarks = enabled;
    BenchmarkSamples = samples > 0 ? samples : 100;
  }
  /// @brief Whether cest::bench measures.
  /// @return True with --benchmark.
  bool benchmarksEnabled() const { return Benchmarks; }
  /// @brief Samples per benchmark.
  /// @return 100 unless --benchmark-samples says otherwise.
  int benchmarkSamples() const { return BenchmarkSamples; }

  /// @brief Give a cest::bench result to the reporters.
  /// @param result The measurement.
  void reportBenchmark(const utils::BenchmarkResult &result) {
    for (const auto &r : Reporters)
      r->onBenchmark(result);
  }

  /// The seed of cest::forAll: --seed when given, else the run's random
  /// seed, else one drawn for the run.
  /// @return The seed.
  std::uint64_t propertySeed() const { return PropertySeed; }

  /// Cases per cest::forAll call without its own count
  /// (`--property-cases`, 100 by default).
  /// @return The count.
  int propertyCases() const { return PropertyCases; }
  /// @brief `--property-cases`.
  /// @param cases Cases per forAll call; 0 or less means 100.
  void setPropertyCases(int cases) { PropertyCases = cases > 0 ? cases : 100; }

  /// Numbers the cest::forAll calls of the running test, so that each one
  /// gets its own inputs.
  /// @return The call's number in the test, from 0.
  std::uint64_t nextPropertyCall() { return PropertyCall++; }
  /// @brief Whether a test is running.
  /// @return True inside a test.
  bool inTest() const { return CurrentTest != nullptr; }
  /// @brief Numbers the death expectations of the running test.
  /// @return The expectation's number, from 1.
  long long nextDeathIndex() { return ++DeathCounter; }
  /// @brief The death expectation a `--cest-death-child=<n>` process runs
  /// (Windows).
  /// @return n; 0 in any other process.
  long long deathChildIndex() const { return DeathChild; }
  /// @brief The test binary, to run it again as a child.
  /// @return Its path.
  const std::string &executable() {
    if (Executable.empty())
      Executable = utils::currentExecutable();
    return Executable;
  }

  /// Timeout of the tests that set none, and whose describes set none
  /// (`--timeout=<ms>`).
  /// @param timeout The timeout; 0 = none.
  void setDefaultTimeout(std::chrono::milliseconds timeout) {
    DefaultTimeout = timeout;
  }

  /**
   * @brief Leave out the tests whose full path matches `pattern`, with the
   *        same matching as setFilter. Applied after the filter.
   * @param pattern The text or regex to find in the path; empty: none.
   * @param useRegex Whether `pattern` is a regex.
   * @throws std::regex_error if `useRegex` is set and `pattern` is invalid.
   */
  void setExclude(const std::string &pattern, bool useRegex = false) {
    ExcludePattern = pattern;
    ExcludeRegex = useRegex ? std::regex(pattern) : std::regex();
    ExcludeIsRegex = useRegex;
  }

  /// --tag / --exclude-tag: run only the tests with one of `included`
  /// (when not empty), and none of `excluded`.
  /// @param included The tags of which a test needs one.
  /// @param excluded The tags a test must not have.
  void setTagFilter(std::vector<std::string> included,
                    std::vector<std::string> excluded) {
    IncludedTags = std::move(included);
    ExcludedTags = std::move(excluded);
  }

  /// @brief cest::setTags: tags of the describe being registered.
  /// @param tags Added to its own.
  void addSuiteTags(const std::vector<std::string> &tags) {
    requireRegistration("setTags()");
    auto &own = currentSuite().Tags;
    own.insert(own.end(), tags.begin(), tags.end());
  }

  /// @brief The `DetectLeaks` option of the test registered last.
  /// @param detect Its choice; nothing follows --detect-leaks.
  void setLastTestLeakCheck(std::optional<bool> detect) {
    currentSuite().Tests.back().DetectLeaks = detect;
  }

  /// Check every test for memory leaks (--detect-leaks), unless it says
  /// otherwise. Needs CEST_LEAK_DETECTION in one source file.
  /// @param detect Whether to check.
  void setDetectLeaks(bool detect) { DetectLeaks = detect; }

  /// @brief The tags of the test registered last.
  /// @param tags Added to its own.
  void setLastTestTags(const std::vector<std::string> &tags) {
    auto &own = currentSuite().Tests.back().Tags;
    own.insert(own.end(), tags.begin(), tags.end());
  }

  /// @brief cest::setTimeout: the default timeout of the describe being
  /// registered.
  /// @param timeout The timeout; 0 = none.
  void setSuiteTimeout(std::chrono::milliseconds timeout) {
    requireRegistration("setTimeout()");
    currentSuite().Timeout = timeout;
  }

  /// @brief The retries of the test registered last (it(name, fn,
  /// options)).
  /// @param retries How many times it runs again after a failure.
  void setLastTestRetries(int retries) {
    currentSuite().Tests.back().Retries = retries;
  }

  /// @brief The running test's timeout.
  /// @return It; 0 = none.
  std::chrono::milliseconds currentTimeout() const { return CurrentTimeout; }

  /// @brief --retries: retries of the tests that set none.
  /// @param retries How many times a failing test runs again.
  void setRetries(int retries) { DefaultRetries = retries; }

  /// @brief --bail: stop after `failures` failed tests.
  /// @param failures The count; 0 = never stop.
  void setBail(long long failures) { BailAfter = failures; }

  /// @brief The timeout of the test registered last.
  /// @param timeout The timeout; 0 = none.
  void setLastTestTimeout(std::chrono::milliseconds timeout) {
    currentSuite().Tests.back().Timeout = timeout;
  }

  /**
   * @brief Run with command-line options (see cest/cli.hpp for the flags).
   * @param argc The argument count, the program name included.
   * @param argv The arguments, in UTF-8.
   * @return See ExitCode.
   */
  int run(int argc, const char *const *argv) {
    const cli::Options opts = cli::parse(argc, argv);

    if (opts.Help) {
      std::cout << cli::usage();
      return 0;
    }
    if (!opts.Error.empty()) {
      std::cerr << "cest: " << opts.Error << "\n\n" << cli::usage();
      return ExitNothingRan;
    }

    if (!opts.Exact.empty())
      setExactTest(opts.Exact);
    setShard(opts.ShardIndex, opts.ShardTotal);

    if (!opts.Filter.empty()) {
      try {
        setFilter(opts.Filter, opts.Regex);
      } catch (const std::regex_error &e) {
        std::cerr << "cest: invalid regular expression '" << opts.Filter
                  << "': " << e.what() << "\n";
        return ExitNothingRan;
      }
    }
    if (!opts.Exclude.empty()) {
      try {
        setExclude(opts.Exclude, opts.Regex);
      } catch (const std::regex_error &e) {
        std::cerr << "cest: invalid regular expression '" << opts.Exclude
                  << "': " << e.what() << "\n";
        return ExitNothingRan;
      }
    }
    setTagFilter(opts.Tags, opts.ExcludedTags);

    if (opts.List != cli::ListFormat::None) {
      const bool narrowed = !opts.Filter.empty() || !opts.Exact.empty() ||
                            !opts.Exclude.empty() || !opts.Tags.empty() ||
                            !opts.ExcludedTags.empty();
      const auto tests = listTests();
      printTests(std::cout, tests, opts.List);
      if (EmptyShard)
        std::cerr << "cest: shard " << ShardIndex << "/" << ShardTotal
                  << " has no tests; the other shards run them\n";
      // An empty shard is not an error: the other shards have the tests.
      return narrowed && tests.empty() && !EmptyShard ? ExitNothingRan : ExitOk;
    }

    setRandomOrder(opts.Randomize,
                   opts.HasSeed ? std::optional(opts.Seed) : std::nullopt);
    if (!opts.NoCache)
      setFailureCache(opts.CachePath, opts.FailedFirst, opts.FailedFirstOnly);

    Isolate = opts.Isolate;
    IsolatedChild = opts.IsolatedChild;
    Worker = opts.Worker;
    DefaultRetries = static_cast<int>(opts.Retries);
    DetectLeaks = opts.DetectLeaks;
    setBenchmarks(opts.Benchmark, static_cast<int>(opts.BenchmarkSamples));
    setPropertyCases(static_cast<int>(opts.PropertyCases));
    FixedPropertySeed = opts.PropertySeed;
    BailAfter = opts.Bail;
    UpdateSnapshots = opts.UpdateSnapshots;
    SnapshotCi = opts.Ci;
    SnapshotDirectory = opts.SnapshotDir;
    if (opts.Jobs == 0) {
      setJobs(static_cast<long long>(std::thread::hardware_concurrency()));
    } else {
      setJobs(opts.Jobs);
    }
    DeathChild = opts.DeathChild;
    if (DeathChild > 0) {
      // Run only up to the requested expectation; report nothing else.
      clearReporters();
      addReporter(std::make_shared<detail::ChildReporter>());
      return run();
    }
    DefaultTimeout = std::chrono::milliseconds(opts.TimeoutMs);
    if (IsolatedChild) {
      if (Worker) {
        // The -j parent writes the paths of this worker's tests on stdin.
        std::string line;
        while (std::getline(std::cin, line)) {
          if (!line.empty() && line.back() == '\r')
            line.pop_back();
          if (!line.empty())
            WorkerPaths.insert(line);
        }
      }
      // Report to the --isolate parent only; see ChildReporter.
      clearReporters();
      addReporter(std::make_shared<detail::ChildReporter>());
      return run();
    }

    clearReporters();
    std::vector<cli::ReporterSpec> specs = opts.Reporters;
    if (specs.empty())
      specs.push_back(cli::ReporterSpec{"console", ""});

    bool hasSummary = false;
    for (const auto &spec : specs) {
      if (spec.Kind == "console" && opts.SummaryOnly) {
        if (!hasSummary)
          addReporter(std::make_shared<reporters::SummaryReporter>());
        hasSummary = true;
        continue;
      }
      if (spec.Kind == "junit") {
        const std::string &explicitPath = spec.Path;
        const std::string path = !explicitPath.empty()  ? explicitPath
                                 : !opts.Output.empty() ? opts.Output
                                                        : "results.xml";
        addReporter(std::make_shared<reporters::JUnitReporter>(path));
        continue;
      }
      if (spec.Kind == "github") {
        addReporter(std::make_shared<reporters::GitHubReporter>(spec.Path));
        continue;
      }
      if (spec.Kind == "json") {
        addReporter(std::make_shared<reporters::JsonReporter>(spec.Path));
        continue;
      }
      if (spec.Kind == "tap") {
        addReporter(std::make_shared<reporters::TapReporter>(spec.Path));
        continue;
      }
      auto console = std::make_shared<reporters::ConsoleReporter>();
      console->setSlowThreshold(
          std::chrono::milliseconds(opts.SlowThresholdMs));
      console->setSlowest(static_cast<std::size_t>(opts.Slowest));
      addReporter(console);
    }
    if (opts.SummaryOnly && !hasSummary)
      addReporter(std::make_shared<reporters::SummaryReporter>());

    if (opts.Repeat <= 1)
      return run();
    return runRepeatedly(opts.Repeat);
  }

  /// --repeat: run the tests `times` times, each with a new seed unless
  /// --seed fixes it.
  /// @param times The number of runs.
  /// @return The first failing run's exit code, or ExitOk.
  int runRepeatedly(long long times) {
    int result = ExitOk;
    std::vector<long long> failedRuns;
    long long done = 0;
    for (long long i = 1; i <= times; ++i) {
      std::cout << "\ncest: run " << i << " of " << times << "\n" << std::flush;
      const int code = run();
      ++done;
      if (code != ExitOk) {
        failedRuns.push_back(i);
        if (result == ExitOk)
          result = code;
      }
      if (bailed())
        break;
    }
    std::cout << "\ncest: " << done << " run(s), ";
    if (failedRuns.empty()) {
      std::cout << "all passed\n";
    } else {
      std::cout << failedRuns.size() << " failed (run";
      for (std::size_t i = 0; i < failedRuns.size(); ++i)
        std::cout << (i == 0 ? " " : ", ") << failedRuns[i];
      std::cout << ")\n";
    }
    std::cout << std::flush;
    return result;
  }

  /// @return See ExitCode.
  int run() {
    if (Reporters.empty()) {
      Reporters.push_back(std::make_shared<reporters::ConsoleReporter>());
    }

    Passed = Failed = Skipped = Todo = 0;
    HookErrorCount = 0;
    HasFocus = false;
    GlobalStarted = GlobalFailed = false;
    GlobalReached = 0;

    for (const auto &warning : DuplicateSuiteWarnings)
      std::cerr << "cest: warning: " << warning << '\n';
    DuplicateSuiteWarnings.clear();

    RanPaths.clear();
    FailedPaths.clear();
    PathStack.clear();

    // What failed last time (only read when the cache is in use).
    std::vector<std::string> previousFailures;
    if (UseCache) {
      std::string warning;
      previousFailures = utils::FailureCache(CacheDirectory).load(warning);
      if (!warning.empty())
        std::cerr << "cest: warning: " << warning << ", ignoring it\n";
    }
    const std::set<std::string> failedBefore(previousFailures.begin(),
                                             previousFailures.end());

    // 1. Filter / exact / failed-only, 2. order, 3. focus (dryRun).
    bool filtering = false;
    int excluded = 0;
    // Before narrowing: a snapshot of a test that exists but does not run
    // is not obsolete.
    AllTestPaths.clear();
    TestFiles.clear();
    collectAllTests(Root, "");
    SnapshotFiles.clear();
    SnapshotCounts = utils::SnapshotSummary();
    narrowTree(failedBefore, filtering, excluded);

    std::uint64_t seed = 0;
    std::unique_ptr<utils::Shuffler> shuffler;
    if (RandomOrder) {
      seed = RandomSeed ? *RandomSeed : utils::makeRandomSeed();
      shuffler = std::make_unique<utils::Shuffler>(seed);
    }
    PropertySeed = FixedPropertySeed ? *FixedPropertySeed
                   : RandomSeed      ? *RandomSeed
                   : RandomOrder     ? seed
                                     : utils::makeRandomSeed();
    if (shuffler || (FailedFirst && !failedBefore.empty()))
      orderTree(Root, "", FailedFirst ? failedBefore : std::set<std::string>(),
                shuffler.get());

    dryRun(Root);

    for (const auto &r : Reporters)
      r->onRunStart(seed, /*passed=*/true);

    if (RandomOrder) {
      for (const auto &r : Reporters)
        r->onRandomSeed(seed);
    }

    if (HasFocus) {
      for (const auto &r : Reporters)
        r->onFocussed();
    }

    PreviousFailures = previousFailures;
    Running = true;
    Parallel = Jobs > 1 && !IsolatedChild;
    if ((Isolate || Parallel) && Executable.empty())
      Executable = utils::currentExecutable();
    const bool savedIsolate = Isolate;
    if (Parallel) {
      // The workers run the hooks and the tests; this process reports.
      Isolate = true;
      startWorkers();
    }
    {
      // A death child lets a crash end it, for the parent to see.
      std::optional<utils::CrashHandler> crashHandler;
      if (DeathChild == 0)
        crashHandler.emplace(&Runner::onCrash, this);
      // In the --isolate parent, the children time their own tests.
      const bool watch = !Isolate && hasTimeouts(Root);
      if (watch)
        startWatchdog();
      runSuite(Root, 0, {}, {});
      if (watch)
        stopWatchdog();
    }
    if (Parallel) {
      if (bailed()) {
        // Give no more tests to the workers; wait for the running ones.
        std::lock_guard<std::mutex> lock(WorkerMutex);
        WorkQueue.clear();
      }
      joinWorkers();
      Isolate = savedIsolate;
    }
    const bool globalTeardownOk = runGlobalTeardown();
    Running = false;

    if (bailed())
      std::cerr << "cest: stopped after " << Failed
                << " failed test(s) (--bail)\n";

    if (filtering) {
      for (const auto &r : Reporters)
        r->onFiltered(excluded);
    }

    finishSnapshots();

    for (const auto &r : Reporters)
      r->onRunEnd(Passed, Failed, Skipped);

    if (UseCache) {
      std::string error;
      const auto next =
          utils::FailureCache::merge(previousFailures, RanPaths, FailedPaths);
      if (!utils::FailureCache(CacheDirectory).save(next, error))
        std::cerr << "cest: warning: " << error << "\n";
    }

    if (GlobalFailed)
      return ExitHookThrew;
    if (Failed > 0)
      return ExitTestFailed;
    if (HookErrorCount > 0 || !globalTeardownOk)
      return ExitHookThrew;
    if (EmptyShard) {
      std::cerr << "cest: shard " << ShardIndex << "/" << ShardTotal
                << " has no tests; the other shards run them\n";
      return ExitOk;
    }
    if (filtering && Passed + Skipped + Todo == 0)
      return ExitNothingRan;
    return ExitOk;
  }

private:
  bool RandomOrder = false;
  std::optional<std::uint64_t> RandomSeed;

  bool UseCache = false;
  std::string CacheDirectory;
  bool FailedFirst = false;
  bool FailedOnly = false;

  std::set<std::string> RanPaths;       ///< Tests executed in this run.
  std::vector<std::string> FailedPaths; ///< Tests that failed in this run.
  std::vector<std::string> PathStack;   ///< Names of the suites being run.

  std::string FilterPattern;
  std::string ExactPath;
  std::uint64_t ShardIndex = 0;
  std::uint64_t ShardTotal = 0;
  /// Set by narrowTree: tests were left after the filter, and none of them
  /// is in this shard.
  bool EmptyShard = false;
  bool FilterIsRegex = false;
  std::regex FilterRegex;
  std::string ExcludePattern; ///< --exclude.
  bool ExcludeIsRegex = false;
  std::regex ExcludeRegex;
  std::vector<std::string> IncludedTags; ///< --tag.
  std::vector<std::string> ExcludedTags; ///< --exclude-tag.

  utils::Suite Root;
  std::vector<utils::Suite> Stack;
  std::vector<std::shared_ptr<reporters::IReporter>> Reporters;
  std::set<std::string> SeenSuiteNames;
  std::vector<std::string> DuplicateSuiteWarnings;

  /// `"My suite"` -> `My suite`; anything else is returned unchanged.
  static std::string unquote(const std::string &text) {
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
      return text.substr(1, text.size() - 2);
    return text;
  }

  int Passed = 0, Failed = 0, Skipped = 0;
  int Todo = 0; ///< it.todo tests: reported, not counted as skipped.
  int HookErrorCount = 0;

  bool Isolate = false;     ///< --isolate: run each test in a child.
  int DefaultRetries = 0;   ///< --retries.
  bool DetectLeaks = false; ///< --detect-leaks.
  bool LeakWarningShown = false;
  /// The running test's timeout, 0 = none (see detail::asyncWaitLimit).
  std::chrono::milliseconds CurrentTimeout{0};
  long long BailAfter = 0; ///< --bail, 0 = never stop early.
  // Snapshots: the options, the files read so far, and what they did.
  struct SnapshotFileState {
    utils::SnapshotEntries Entries;
    std::set<utils::SnapshotKey> Used;
    bool Dirty = false;
    std::string Error; ///< Could not be read: neither used nor written.
  };
  bool UpdateSnapshots = false;
  bool SnapshotCi = false;
  std::string SnapshotDirectory; ///< --snapshot-dir, empty = by the tests.
  long long SnapshotCounter = 0; ///< Unnamed snapshots of the running test.
  std::map<std::string, SnapshotFileState> SnapshotFiles;
  utils::SnapshotSummary SnapshotCounts;
  std::set<std::string> AllTestPaths; ///< Every test, before narrowing.
  std::set<std::string> TestFiles;    ///< The source files of TEST_SUITEs.
  std::vector<std::string> FileStack; ///< Of the suites being run.
  long long Jobs = 1;                 ///< -j: worker processes.
  bool Parallel = false;              ///< This run uses -j workers.
  bool Worker = false;                ///< This process is a -j worker.
  bool GlobalStarted = false;         ///< The global setups were run, this run.
  bool GlobalFailed = false;          ///< One of them threw: no test runs.
  std::size_t GlobalReached = 0;      ///< Entries whose setup succeeded.
  std::set<std::string> WorkerPaths;  ///< The tests a worker runs.
  // -j: the chunks of tests not yet given to a worker, the results, and
  // the threads that each wait for one worker process at a time.
  std::deque<std::vector<std::string>> WorkQueue;
  std::set<std::string> ScheduledPaths;
  std::map<std::string, detail::IsolatedResult> WorkerResults;
  std::mutex WorkerMutex;
  std::condition_variable WorkerDone;
  std::vector<std::thread> WorkerThreads;
  bool IsolatedChild = false; ///< This process is such a child.
  std::string Executable;     ///< This binary, run again by --isolate.
  long long DeathChild = 0;   ///< --cest-death-child=<n>, 0 = no.
  long long DeathCounter = 0; ///< Death expectations of the running test.

  /// The tests are running: nothing can be registered (requireRegistration).
  bool Running = false;

  // What is running, for the crash report.
  const utils::TestCase *CurrentTest = nullptr;
  std::string CurrentTestPath;
  std::uint64_t PropertySeed = 0;
  bool Benchmarks = false;
  int BenchmarkSamples = 100;
  std::optional<std::uint64_t> FixedPropertySeed; ///< From the parent.
  int PropertyCases = 100;
  std::uint64_t PropertyCall = 0;
  std::chrono::steady_clock::time_point CurrentStart;
  const utils::Suite *CurrentHookSuite = nullptr;
  std::string CurrentHook;
  std::vector<std::pair<const utils::Suite *, int>> OpenSuites;

  // Timeouts: the effective timeout of each open suite, and the watchdog.
  std::chrono::milliseconds DefaultTimeout{0};
  std::vector<std::chrono::milliseconds> SuiteTimeouts;
  /// Never destroyed while it runs: a test (or a death test's child) that
  /// calls exit() would otherwise destroy a joinable std::thread, which
  /// calls std::terminate. Deleted by stopWatchdog, after the join.
  std::thread *Watchdog = nullptr;
  /// Never destroyed either. In a forked death test child, the watchdog's
  /// wait is still registered on the condition variable but its thread is
  /// gone, and glibc's pthread_cond_destroy waits for it forever.
  std::mutex &WatchMutex = *new std::mutex;
  std::condition_variable &WatchChanged = *new std::condition_variable;
  bool WatchArmed = false;
  bool WatchStop = false;
  std::chrono::steady_clock::time_point WatchDeadline;
  std::chrono::milliseconds WatchLimit{0};
  std::vector<std::string> PreviousFailures;
  bool HasFocus = false;

  Runner() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
  }

  utils::Suite &currentSuite() { return Stack.empty() ? Root : Stack.back(); }

  /// Throws when the tests are running. What a test or a hook registers would
  /// never run, and would change the lists of suites being iterated.
  void requireRegistration(const std::string &function) const {
    if (!Running)
      return;
    std::string where = "while the tests are running";
    if (CurrentTest != nullptr)
      where = "inside the test \"" + CurrentTestPath + "\"";
    else if (!CurrentHook.empty())
      where = "inside the " + CurrentHook + " hook";
    throw std::logic_error("cest: " + function + " was called " + where +
                           "; call it in a describe or a TEST_SUITE");
  }

  /// Two tests with one name in one describe share a path: --filter,
  /// --exact and the failure cache cannot tell them apart. Both still run;
  /// the warning is printed when the run starts.
  void warnIfDuplicateTest(const std::string &name) {
    const auto &tests = currentSuite().Tests;
    const bool seen = std::any_of(
        tests.begin(), tests.end(),
        [&name](const utils::TestCase &t) { return t.Name == name; });
    if (!seen)
      return;
    std::string path;
    std::string file;
    for (const auto &s : Stack) {
      path = utils::joinTestPath(path, s.Name);
      if (!s.File.empty())
        file = s.File;
    }
    path = utils::joinTestPath(path, name);
    DuplicateSuiteWarnings.push_back(
        "test \"" + path + "\" is defined more than once" +
        (file.empty() ? std::string() : " in " + file) +
        "; both run, but --filter, --exact and the failure cache cannot "
        "tell them apart");
  }

  using HookList = std::vector<Void>;

  /// The message reporters receive for a failed assertion: what failed, then
  /// `at <file>:<line>` on its own line when the location is known.
  static std::string failureMessage(const AssertionError &error) {
    return withLocation(error.what(), error.where());
  }

  static std::string withLocation(const std::string &text,
                                  const detail::SourceLocation &where) {
    std::string message = text;
    if (detail::hasLocation(where)) {
      message += "\nat ";
      message += where.file_name();
      message += ':';
      message += std::to_string(where.line());
    }
    return message;
  }

  /// The soft failures of a test, then its hard failure if any: alone, as
  /// a plain failure, or numbered under "N assertions failed".
  static std::string
  softFailureMessage(const std::vector<detail::SoftFailure> &failures,
                     const std::string &hardFailure) {
    std::vector<std::string> messages;
    for (const auto &f : failures)
      messages.push_back(withLocation(f.Message, f.Where));
    if (!hardFailure.empty())
      messages.push_back(hardFailure);
    if (messages.size() == 1)
      return messages.front();
    std::string out = std::to_string(messages.size()) + " assertions failed";
    for (std::size_t i = 0; i < messages.size(); ++i) {
      const std::string number = std::to_string(i + 1) + ") ";
      std::string body = messages[i];
      std::string indented;
      std::size_t start = 0;
      bool first = true;
      while (start <= body.size()) {
        std::size_t end = body.find('\n', start);
        if (end == std::string::npos)
          end = body.size();
        indented += (first ? number : std::string(number.size(), ' ')) +
                    body.substr(start, end - start) + "\n";
        first = false;
        start = end + 1;
      }
      indented.pop_back();
      out += "\n" + indented;
    }
    return out;
  }

  /// Run every hook in `hooks`. If any throw, dispatch onHookError to all
  /// reporters and return false. The first failure's message is written to
  /// `errOut`.
  /// Whether to check `t` for leaks; warns once when asked for without
  /// CEST_LEAK_DETECTION.
  bool leakCheckFor(const utils::TestCase &t) {
    const bool wanted = t.DetectLeaks ? *t.DetectLeaks : DetectLeaks;
    if (!wanted)
      return false;
    const auto &counters = detail::GLeakCounters;
    if (counters.Installed.load(std::memory_order_relaxed))
      return true;
    if (!LeakWarningShown) {
      LeakWarningShown = true;
      std::cerr << "cest: warning: leak detection is off: "
                << (counters.UnderSanitizer.load(std::memory_order_relaxed)
                        ? "built with a sanitizer that replaces operator "
                          "new (AddressSanitizer reports leaks itself)"
                        : "define CEST_LEAK_DETECTION in one source file "
                          "before including cest.hpp")
                << "\n";
    }
    return false;
  }

  /// What a global setup or teardown threw.
  static std::string thrownMessage() {
    try {
      throw;
    } catch (const AssertionError &e) {
      return failureMessage(e);
    } catch (const std::exception &e) {
      return e.what();
    } catch (...) {
      return "unknown throw";
    }
  }

  /// Run the global setups, once per run, before the first hook or test
  /// that runs in this process. False when one threw: then no test runs.
  bool ensureGlobalSetup() {
    if (GlobalStarted)
      return !GlobalFailed;
    GlobalStarted = true;
    const auto &hooks = detail::globalHooks();
    for (GlobalReached = 0; GlobalReached < hooks.size(); ++GlobalReached) {
      const auto &hook = hooks[GlobalReached];
      if (!hook.SetUp)
        continue;
      try {
        hook.SetUp();
      } catch (...) {
        std::cerr << "cest: " << hook.Name << " failed: " << thrownMessage()
                  << "\ncest: no test was run\n"
                  << std::flush;
        GlobalFailed = true;
        return false;
      }
    }
    return true;
  }

  /// The teardowns of the entries whose setup succeeded, in reverse order.
  /// False when one threw.
  bool runGlobalTeardown() {
    if (!GlobalStarted)
      return true;
    bool ok = true;
    const auto &hooks = detail::globalHooks();
    for (std::size_t i = GlobalReached; i-- > 0;) {
      if (!hooks[i].TearDown)
        continue;
      try {
        hooks[i].TearDown();
      } catch (...) {
        std::cerr << "cest: " << hooks[i].Name
                  << " failed in its teardown: " << thrownMessage() << "\n"
                  << std::flush;
        ok = false;
      }
    }
    GlobalStarted = false;
    return ok;
  }

  bool runHooks(const HookList &hooks, const utils::Suite &owner,
                const std::string &hookName, std::string &errOut) {
    bool ok = true;
    for (const auto &h : hooks) {
      try {
        h();
      } catch (const AssertionError &e) {
        std::string msg = failureMessage(e);
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      } catch (const std::exception &e) {
        std::string msg = e.what();
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      } catch (...) {
        std::string msg = "unknown throw";
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      }
    }
    return ok;
  }

  /// runHooks for the beforeAll or afterAll hooks of `owner`, then give
  /// the time they took to the reporters (for --slowest).
  void runTimedHooks(const HookList &hooks, const utils::Suite &owner,
                     const std::string &hookName, std::string &errOut) {
    if (hooks.empty())
      return;
    const auto start = std::chrono::steady_clock::now();
    runHooks(hooks, owner, hookName, errOut);
    reportHookTiming({hookName, currentPath(),
                      FileStack.empty() ? std::string() : FileStack.back(),
                      std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now() - start)});
  }

  void reportHookTiming(const reporters::HookTiming &timing) {
    for (const auto &r : Reporters)
      r->onHookTimed(timing);
  }

  void runSuite(const utils::Suite &s, int depth, HookList inheritedBeforeEach,
                HookList inheritedAfterEach) {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant) {
      return;
    }
    if (bailed() || GlobalFailed)
      return;

    // Notify reporters that we're entering this suite. The synthetic Root
    // suite (no name, no IsTestSuiteRoot) is silent — we don't fire events
    // for it because reporters don't need to know about it.
    bool isReportable = !s.Name.empty() || s.IsTestSuiteRoot;
    if (isReportable) {
      for (const auto &r : Reporters)
        r->onSuiteStart(s, depth);
      OpenSuites.emplace_back(&s, depth);
    }

    PathStack.push_back(s.Name);
    if (!s.File.empty())
      FileStack.push_back(s.File);
    SuiteTimeouts.push_back(s.Timeout.count() > 0   ? s.Timeout
                            : SuiteTimeouts.empty() ? DefaultTimeout
                                                    : SuiteTimeouts.back());

    int childDepth = isReportable ? depth + 1 : depth;
    // The IsTestSuiteRoot wrapper is transparent to indentation: its children
    // appear at the same logical depth as if the wrapper didn't exist.
    if (s.IsTestSuiteRoot)
      childDepth = depth;

    // beforeAll. With --isolate, hooks run in each child instead.
    std::string hookErr;
    if (!s.Skipped && !Isolate &&
        (s.BeforeAll.empty() || ensureGlobalSetup())) {
      CurrentHookSuite = &s;
      CurrentHook = "beforeAll";
      runTimedHooks(s.BeforeAll, s, "beforeAll", hookErr);
      CurrentHookSuite = nullptr;
      CurrentHook.clear();
    }

    // Build the per-test hook chains.
    HookList effectiveBefore = inheritedBeforeEach;
    HookList effectiveAfter;
    if (!s.Skipped) {
      for (const auto &h : s.BeforeEach)
        effectiveBefore.push_back(h);
      for (const auto &h : s.AfterEach)
        effectiveAfter.push_back(h);
    }
    for (const auto &h : inheritedAfterEach)
      effectiveAfter.push_back(h);

    // Tests
    for (const auto &t : s.Tests) {
      if (bailed() || GlobalFailed)
        break;
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed) {
        continue;
      }

      if (t.Todo) {
        for (const auto &r : Reporters)
          r->onTestTodo(t);
        ++Todo;
        continue;
      }

      if (t.Skipped) {
        for (const auto &r : Reporters)
          r->onTestSkip(t);
        ++Skipped;
        continue;
      }

      if (Isolate) {
        runIsolated(s, t, utils::joinTestPath(currentPath(), t.Name));
        continue;
      }

      if (!ensureGlobalSetup())
        break;

      CurrentTest = &t;
      CurrentTestPath = utils::joinTestPath(currentPath(), t.Name);
      if (Worker)
        std::cout << detail::childMarker("begin", CurrentTestPath)
                  << std::flush;
      const auto timeout =
          t.Timeout.count() > 0 ? t.Timeout : SuiteTimeouts.back();
      CurrentTimeout = timeout;
      const int retries = t.Retries >= 0 ? t.Retries : DefaultRetries;

      // Each attempt runs the beforeEach hooks, the test and the afterEach
      // hooks; a failing test is run again up to `retries` times.
      bool ok = true;
      std::string errMsg;
      std::string firstFailure;
      int attempt = 0;
      std::chrono::steady_clock::time_point start;
      for (;;) {
        ++attempt;
        ok = true;
        errMsg.clear();
        start = std::chrono::steady_clock::now();
        CurrentStart = start;
        DeathCounter = 0;
        SnapshotCounter = 0;
        PropertyCall = 0;
        detail::softState().Failures.clear();
        detail::infoState().Unwound.clear();
        if (timeout.count() > 0)
          armWatchdog(start, timeout);

        // Created before the leak window: in a debug MSVC STL, even an
        // empty std::string allocates.
        std::string beforeEachErr;
        std::string afterEachErr;
        const bool checkLeaks = leakCheckFor(t);
        if (checkLeaks)
          detail::beginLeakWindow();

        if (!runHooks(effectiveBefore, s, "beforeEach", beforeEachErr)) {
          ok = false;
          errMsg = beforeEachErr;
        }

        if (ok) {
          try {
            t.Function();
          } catch (const AssertionError &e) {
            ok = false;
            errMsg = failureMessage(e); // Has its context already.
          } catch (const std::exception &e) {
            ok = false;
            errMsg = std::string("threw: ") + e.what() +
                     detail::contextLines(detail::infoState().Unwound);
          } catch (...) {
            ok = false;
            errMsg = "unknown throw" +
                     detail::contextLines(detail::infoState().Unwound);
          }
          detail::infoState().Unwound.clear();
        }

        if (!runHooks(effectiveAfter, s, "afterEach", afterEachErr)) {
          if (ok) {
            ok = false;
            errMsg = afterEachErr;
          }
        }
        // Closed before the failure handling below allocates. A failed
        // test is not checked: its message was allocated in the window.
        const detail::LeakReport leaks =
            checkLeaks ? detail::endLeakWindow() : detail::LeakReport{};
        if (ok && leaks.Count > 0) {
          ok = false;
          errMsg = detail::describeLeaks(leaks);
        }

        // Soft failures fail the test too, listed before a hard failure.
        auto &softFailures = detail::softState().Failures;
        if (!softFailures.empty()) {
          errMsg =
              softFailureMessage(softFailures, ok ? std::string() : errMsg);
          ok = false;
          softFailures.clear();
        }

        // it.failing: a failure is what was expected.
        if (t.ExpectFail) {
          if (ok)
            errMsg = "this test was expected to fail, but it passed; remove "
                     "`.failing`";
          else
            errMsg.clear();
          ok = !ok;
        }

        // The measured time covers the test body and its beforeEach /
        // afterEach hooks, for the last attempt.
        if (timeout.count() > 0)
          disarmWatchdog();
        if (ok || attempt > retries)
          break;
        if (firstFailure.empty())
          firstFailure = errMsg;
      }
      if (!ok && attempt > 1)
        errMsg += "\nfailed " + std::to_string(attempt) + " attempts";

      const auto end = std::chrono::steady_clock::now();
      const auto duration =
          std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
      CurrentTest = nullptr;

      const std::string testPath = utils::joinTestPath(currentPath(), t.Name);
      RanPaths.insert(testPath);

      if (ok) {
        if (attempt > 1) {
          for (const auto &r : Reporters)
            r->onTestRetried(t, attempt, firstFailure);
        }
        for (const auto &r : Reporters)
          r->onTestPass(t, duration);
        ++Passed;
      } else {
        FailedPaths.push_back(testPath);
        for (const auto &r : Reporters)
          r->onTestFail(t, errMsg, duration);
        ++Failed;
      }
    }

    // Children
    HookList childBefore = inheritedBeforeEach;
    HookList childAfter;
    if (!s.Skipped) {
      for (const auto &h : s.BeforeEach)
        childBefore.push_back(h);
      for (const auto &h : s.AfterEach)
        childAfter.push_back(h);
    }
    for (const auto &h : inheritedAfterEach)
      childAfter.push_back(h);

    for (const auto &c : s.Children) {
      if (bailed() || GlobalFailed)
        break;
      runSuite(c, childDepth, childBefore, childAfter);
    }

    // afterAll
    if (!s.Skipped && !Isolate && !GlobalFailed) {
      std::string afterAllErr;
      CurrentHookSuite = &s;
      CurrentHook = "afterAll";
      runTimedHooks(s.AfterAll, s, "afterAll", afterAllErr);
      CurrentHookSuite = nullptr;
      CurrentHook.clear();
    }

    PathStack.pop_back();
    if (!s.File.empty())
      FileStack.pop_back();
    SuiteTimeouts.pop_back();

    if (isReportable) {
      OpenSuites.pop_back();
      for (const auto &r : Reporters)
        r->onSuiteEnd(s, depth);
    }
  }

  /// CrashHandler callback: see reportCrash.
  static void onCrash(const std::string &crash, void *context) {
    static_cast<Runner *>(context)->reportCrash(crash);
  }

  /// Whether any test or describe sets a timeout, or --timeout was given.
  bool hasTimeouts(const utils::Suite &s) const {
    if (DefaultTimeout.count() > 0 || s.Timeout.count() > 0)
      return true;
    for (const auto &t : s.Tests) {
      if (t.Timeout.count() > 0)
        return true;
    }
    for (const auto &c : s.Children) {
      if (hasTimeouts(c))
        return true;
    }
    return false;
  }

  /// The watchdog thread waits for the deadline of the running test. A C++
  /// thread cannot be stopped from outside, so a test that runs past its
  /// deadline is reported, and the process ends (see reportTimeout).
  void startWatchdog() {
    WatchStop = false;
    WatchArmed = false;
    Watchdog = new std::thread([this]() {
      std::unique_lock<std::mutex> lock(WatchMutex);
      while (!WatchStop) {
        if (!WatchArmed) {
          WatchChanged.wait(lock);
          continue;
        }
        if (WatchChanged.wait_until(lock, WatchDeadline) ==
                std::cv_status::timeout &&
            WatchArmed && std::chrono::steady_clock::now() >= WatchDeadline)
          reportTimeout(); // Ends the process, with the lock held.
      }
    });
  }

  void stopWatchdog() {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchStop = true;
    }
    WatchChanged.notify_all();
    Watchdog->join();
    delete Watchdog;
    Watchdog = nullptr;
  }

  void armWatchdog(std::chrono::steady_clock::time_point start,
                   std::chrono::milliseconds limit) {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchArmed = true;
      WatchDeadline = start + limit;
      WatchLimit = limit;
    }
    WatchChanged.notify_all();
  }

  /// Once this returns, the watchdog can no longer report this test.
  void disarmWatchdog() {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchArmed = false;
    }
    WatchChanged.notify_all();
  }

  /// On the watchdog thread, with WatchMutex held: the running test failed
  /// by timing out. The main thread is still inside the test, and only
  /// takes WatchMutex after it, so it cannot report anything meanwhile.
  [[noreturn]] void reportTimeout() {
    const std::string message =
        "timed out after " + std::to_string(WatchLimit.count()) + " ms";
    if (IsolatedChild) {
      std::cout << detail::childMarker("timedout", message) << std::flush;
    } else {
      std::cerr << "\ncest: test \"" << CurrentTestPath << "\" " << message
                << std::endl;
      endRunAbruptly(message, false);
    }
    std::fflush(stdout);
    std::fflush(stderr);
    detail::flushCoverage();
    std::_Exit(ExitCrashed);
  }

  /// Report a crash with what is known: the running test (or hook) fails,
  /// the open suites are closed, and the reporters finish, so a JUnit file
  /// is still written. The process then exits with ExitCrashed.
  void reportCrash(const std::string &crash) {
    if (Worker && CurrentTest == nullptr) {
      // A hook outside a test: the parent gives it to the next test.
      std::cout << detail::childMarker("hook", (CurrentHook.empty()
                                                    ? std::string("beforeAll")
                                                    : CurrentHook) +
                                                   " crashed: " + crash)
                << std::flush;
      return;
    }
    if (IsolatedChild) {
      const std::string where = CurrentTest == nullptr && !CurrentHook.empty()
                                    ? " in " + CurrentHook
                                    : std::string();
      std::cout << detail::childMarker("crashed", crash + where) << std::flush;
      return;
    }

    std::string where = "the run";
    if (CurrentTest != nullptr)
      where = "test \"" + CurrentTestPath + "\"";
    else if (CurrentHookSuite != nullptr)
      where = CurrentHook + " of \"" + currentPath() + "\"";
    std::cerr << "\ncest: " << where << " crashed: " << crash << std::endl;
    endRunAbruptly(crash, true);
  }

  /// The end of reportCrash and reportTimeout: fail the running test with
  /// `message` (as a crash, or as a failure), close the open suites, let
  /// the reporters finish and save the failure cache.
  void endRunAbruptly(const std::string &message, bool crash) {
    if (CurrentTest != nullptr) {
      const auto duration =
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now() - CurrentStart);
      for (const auto &r : Reporters) {
        if (crash)
          r->onTestCrash(*CurrentTest, message, duration);
        else
          r->onTestFail(*CurrentTest, message, duration);
      }
      ++Failed;
      RanPaths.insert(CurrentTestPath);
      FailedPaths.push_back(CurrentTestPath);
    } else if (CurrentHookSuite != nullptr) {
      for (const auto &r : Reporters)
        r->onHookError(*CurrentHookSuite, CurrentHook, "crashed: " + message);
      ++HookErrorCount;
    }

    for (auto it = OpenSuites.rbegin(); it != OpenSuites.rend(); ++it) {
      for (const auto &r : Reporters)
        r->onSuiteEnd(*it->first, it->second);
    }
    for (const auto &r : Reporters)
      r->onRunEnd(Passed, Failed, Skipped);

    if (UseCache) {
      std::string error;
      const auto next =
          utils::FailureCache::merge(PreviousFailures, RanPaths, FailedPaths);
      utils::FailureCache(CacheDirectory).save(next, error);
    }
    std::cout.flush();
    std::cerr.flush();
  }

  /// --isolate: run one test in a child process and report its result as
  /// if it had run here.
  SnapshotFileState &snapshotFile(const std::string &file) {
    auto found = SnapshotFiles.find(file);
    if (found == SnapshotFiles.end()) {
      found = SnapshotFiles.emplace(file, SnapshotFileState()).first;
      utils::readSnapshotFile(file, found->second.Entries, found->second.Error);
    }
    return found->second;
  }

  /// Record what a snapshot did (here, or in an --isolate / -j child).
  void applySnapshot(const std::string &status, const std::string &file,
                     const utils::SnapshotKey &key, const std::string &value) {
    SnapshotFileState &state = snapshotFile(file);
    state.Used.insert(key);
    if (status == "written" || status == "updated") {
      state.Entries[key] = value;
      state.Dirty = true;
    }
    if (status == "passed")
      ++SnapshotCounts.Passed;
    else if (status == "failed")
      ++SnapshotCounts.Failed;
    else if (status == "written")
      ++SnapshotCounts.Written;
    else if (status == "updated")
      ++SnapshotCounts.Updated;
  }

  void collectAllTests(const utils::Suite &s, const std::string &prefix) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    if (!s.File.empty())
      TestFiles.insert(s.File);
    for (const auto &t : s.Tests)
      AllTestPaths.insert(utils::joinTestPath(path, t.Name));
    for (const auto &c : s.Children)
      collectAllTests(c, path);
  }

  /// At the end of a run: find the obsolete snapshots (of a test that no
  /// longer exists, or that passed without using them), remove them with
  /// -u, write the files that changed, and tell the reporters.
  void finishSnapshots() {
    if (IsolatedChild || DeathChild > 0)
      return;
    for (const auto &source : TestFiles)
      snapshotFile(
          utils::snapshotPathFor(source, SnapshotDirectory).generic_string());
    const std::set<std::string> failed(FailedPaths.begin(), FailedPaths.end());
    for (auto &[file, state] : SnapshotFiles) {
      if (!state.Error.empty())
        continue;
      for (auto it = state.Entries.begin(); it != state.Entries.end();) {
        const utils::SnapshotKey &key = it->first;
        const bool passed =
            RanPaths.count(key.first) > 0 && failed.count(key.first) == 0;
        if (state.Used.count(key) == 0 &&
            (AllTestPaths.count(key.first) == 0 || passed)) {
          if (UpdateSnapshots) {
            it = state.Entries.erase(it);
            state.Dirty = true;
            ++SnapshotCounts.Removed;
            continue;
          }
          ++SnapshotCounts.Obsolete;
          SnapshotCounts.ObsoleteNames.push_back(file + ": " + key.first +
                                                 " (" + key.second + ")");
        }
        ++it;
      }
      std::string error;
      if (state.Dirty && !utils::writeSnapshotFile(file, state.Entries, error))
        std::cerr << "cest: warning: " << error << "\n";
    }
    for (const auto &r : Reporters)
      r->onSnapshots(SnapshotCounts);
  }

  /// --bail: whether enough tests failed to stop the run.
  bool bailed() const { return BailAfter > 0 && Failed >= BailAfter; }

  /// The arguments of an --isolate child or a -j worker.
  std::vector<std::string> childArguments() const {
    std::vector<std::string> args{"--no-random", "--no-cache",
                                  "--cest-property-seed=" +
                                      std::to_string(PropertySeed)};
    if (PropertyCases != 100)
      args.push_back("--property-cases=" + std::to_string(PropertyCases));
    if (DefaultRetries > 0)
      args.push_back("--retries=" + std::to_string(DefaultRetries));
    if (DetectLeaks)
      args.push_back("--detect-leaks");
    if (Benchmarks)
      args.push_back("--benchmark-samples=" + std::to_string(BenchmarkSamples));
    if (UpdateSnapshots)
      args.push_back("--update-snapshots");
    if (SnapshotCi)
      args.push_back("--ci");
    if (!SnapshotDirectory.empty())
      args.push_back("--snapshot-dir=" + SnapshotDirectory);
    if (DefaultTimeout.count() > 0)
      args.push_back("--timeout=" + std::to_string(DefaultTimeout.count()));
    return args;
  }

  /// --isolate: run one test in a child process and report its result as
  /// if it had run here. With -j, wait for the worker that runs it instead.
  void runIsolated(const utils::Suite &s, const utils::TestCase &t,
                   const std::string &path) {
    const auto start = std::chrono::steady_clock::now();
    detail::IsolatedResult result;
    if (Parallel && ScheduledPaths.count(path) > 0) {
      std::unique_lock<std::mutex> lock(WorkerMutex);
      WorkerDone.wait(lock, [&] { return WorkerResults.count(path) > 0; });
      result = WorkerResults[path];
    } else {
      std::vector<std::string> args = childArguments();
      args.insert(args.begin(), "--exact=" + path);
      args.push_back("--cest-isolated-child");
      const utils::ProcessResult child = utils::runProcess(Executable, args);
      result.Started = child.Started;
      result.Crashed = child.Crashed;
      result.Crash = child.Crash;
      result.ExitCode = child.ExitCode;
      result.Report = detail::parseChildOutput(child.Output);
    }
    const auto duration =
        result.Report.DurationNs >= 0
            ? std::chrono::nanoseconds(result.Report.DurationNs)
            : std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now() - start);
    const detail::ChildReport &report = result.Report;

    RanPaths.insert(path);
    const auto fail = [&](const std::string &message, bool crashed) {
      FailedPaths.push_back(path);
      for (const auto &r : Reporters) {
        if (crashed)
          r->onTestCrash(t, message, duration);
        else
          r->onTestFail(t, message, duration);
      }
      ++Failed;
    };

    for (const auto &[hook, message] : report.HookErrors) {
      for (const auto &r : Reporters)
        r->onHookError(s, hook, message);
      ++HookErrorCount;
    }

    for (const auto &line : report.Benchmarks) {
      utils::BenchmarkResult benchmark;
      if (utils::decodeBenchmark(line, benchmark))
        reportBenchmark(benchmark);
    }

    for (const auto &line : report.HookTimes) {
      reporters::HookTiming timing;
      if (detail::decodeHookTiming(line, timing))
        reportHookTiming(timing);
    }

    for (const auto &line : report.Snapshots) {
      std::vector<std::string> fields;
      std::size_t at = 0;
      for (int i = 0; i < 4; ++i) {
        const std::size_t end = line.find('\x1f', at);
        if (end == std::string::npos)
          break;
        fields.push_back(line.substr(at, end - at));
        at = end + 1;
      }
      if (fields.size() == 4)
        applySnapshot(fields[0], fields[1], {fields[2], fields[3]},
                      line.substr(at));
    }

    const std::string output = detail::childOutputSuffix(report.Output);
    if (!result.Started) {
      fail("could not run '" + Executable + "'", false);
    } else if (report.Status == "crashed") {
      fail(report.Message + output, true);
    } else if (result.Crashed) {
      fail(result.Crash + output, true);
    } else if (report.Status == "failed" || report.Status == "timedout") {
      fail(report.Message + output, false);
    } else if (report.Status == "passed") {
      if (report.Attempts > 1) {
        for (const auto &r : Reporters)
          r->onTestRetried(t, report.Attempts, report.FirstFailure);
      }
      for (const auto &r : Reporters)
        r->onTestPass(t, duration);
      ++Passed;
    } else if (report.Status == "skipped") {
      RanPaths.erase(path);
      for (const auto &r : Reporters)
        r->onTestSkip(t);
      ++Skipped;
    } else {
      fail("the isolated test reported no result (exit code " +
               std::to_string(result.ExitCode) + ")" + output,
           false);
    }
  }

  /// The paths of the tests runSuite will run (not report as skipped), in
  /// its order: what the -j workers are given.
  void collectRunPaths(const utils::Suite &s, const std::string &prefix,
                       std::vector<std::string> &out) const {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant)
      return;
    const std::string path = utils::joinTestPath(prefix, s.Name);
    for (const auto &t : s.Tests) {
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed)
        continue;
      if (!t.Skipped && !t.Todo)
        out.push_back(utils::joinTestPath(path, t.Name));
    }
    for (const auto &c : s.Children)
      collectRunPaths(c, path, out);
  }

  /// -j: cut the tests into chunks (about four per worker, so that a
  /// slow chunk does not hold the others back) and start the workers.
  void startWorkers() {
    std::vector<std::string> all;
    collectRunPaths(Root, "", all);
    std::vector<std::string> paths;
    ScheduledPaths.clear();
    for (const auto &path : all) {
      if (ScheduledPaths.insert(path).second)
        paths.push_back(path);
    }
    WorkerResults.clear();
    WorkQueue.clear();
    const std::size_t jobs = static_cast<std::size_t>(Jobs);
    const std::size_t size =
        std::max<std::size_t>(1, (paths.size() + jobs * 4 - 1) / (jobs * 4));
    for (std::size_t i = 0; i < paths.size(); i += size)
      WorkQueue.emplace_back(
          paths.begin() + static_cast<std::ptrdiff_t>(i),
          paths.begin() +
              static_cast<std::ptrdiff_t>((std::min)(i + size, paths.size())));
    const std::size_t threads = (std::min)(jobs, WorkQueue.size());
    for (std::size_t i = 0; i < threads; ++i)
      WorkerThreads.emplace_back([this]() { workerLoop(); });
  }

  void joinWorkers() {
    for (auto &thread : WorkerThreads)
      thread.join();
    WorkerThreads.clear();
  }

  void workerLoop() {
    for (;;) {
      std::vector<std::string> chunk;
      {
        std::lock_guard<std::mutex> lock(WorkerMutex);
        if (WorkQueue.empty())
          return;
        chunk = std::move(WorkQueue.front());
        WorkQueue.pop_front();
      }
      runChunk(std::move(chunk));
    }
  }

  void storeResult(const std::string &path, detail::IsolatedResult result) {
    {
      std::lock_guard<std::mutex> lock(WorkerMutex);
      WorkerResults.emplace(path, std::move(result));
    }
    WorkerDone.notify_all();
  }

  /// Run `paths` in worker processes until each has a result. A worker
  /// that crashes or times out fails that test only: the tests it did not
  /// reach go to a new worker.
  void runChunk(std::vector<std::string> paths) {
    std::vector<std::string> args = childArguments();
    args.push_back("--cest-worker");
    while (!paths.empty()) {
      std::string input;
      for (const auto &path : paths)
        input += path + "\n";
      const utils::ProcessResult child =
          utils::runProcess(Executable, args, input);
      if (!child.Started) {
        for (const auto &path : paths) {
          detail::IsolatedResult result;
          result.Started = false;
          storeResult(path, result);
        }
        return;
      }

      const detail::WorkerOutput output =
          detail::splitWorkerOutput(child.Output);
      const bool died = child.Crashed || child.ExitCode == ExitCrashed;
      bool diedInTest = false;
      for (std::size_t i = 0; i < output.Tests.size(); ++i) {
        const auto &[path, text] = output.Tests[i];
        detail::IsolatedResult result;
        result.Report = detail::parseChildOutput(text);
        result.ExitCode = child.ExitCode;
        const bool last = i + 1 == output.Tests.size();
        if (last && died &&
            (result.Report.Status.empty() ||
             result.Report.Status == "crashed" ||
             result.Report.Status == "timedout")) {
          diedInTest = true;
          result.Crashed = result.Report.Status.empty();
          result.Crash = child.Crashed ? child.Crash
                                       : "the worker process ended with "
                                         "code " +
                                             std::to_string(child.ExitCode);
        }
        paths.erase(std::remove(paths.begin(), paths.end(), path), paths.end());
        storeResult(path, std::move(result));
      }

      if (!died) {
        // It ended normally: what it did not report, it did not run.
        for (const auto &path : paths) {
          detail::IsolatedResult result;
          result.ExitCode = child.ExitCode;
          result.Report = detail::parseChildOutput(output.Trailing);
          result.Report.Status.clear();
          storeResult(path, std::move(result));
        }
        return;
      }
      if (!diedInTest && !paths.empty()) {
        // It died between tests (a beforeAll): the next test fails, with
        // the hook's error, so that every round makes progress.
        detail::IsolatedResult result;
        result.Report = detail::parseChildOutput(output.Trailing);
        result.Crashed = true;
        result.Crash = "the worker process crashed before the test began" +
                       (child.Crashed ? ": " + child.Crash : std::string());
        storeResult(paths.front(), std::move(result));
        paths.erase(paths.begin());
      }
    }
  }

  /// Remove the tests the filter, setExactTest and --failed-first-only
  /// exclude. `filtering` is set when any of them applies.
  void narrowTree(const std::set<std::string> &failedBefore, bool &filtering,
                  int &excluded) {
    resolveTags(Root, {});

    if (!FilterPattern.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return matchesFilter(path);
      });
    }

    if (!ExcludePattern.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return ExcludeIsRegex ? !std::regex_search(path, ExcludeRegex)
                              : path.find(ExcludePattern) == std::string::npos;
      });
    }

    if (!IncludedTags.empty() || !ExcludedTags.empty()) {
      filtering = true;
      excluded += applyTestFilter(
          Root, "", [this](const std::string &, const utils::TestCase &t) {
            const auto has = [&t](const std::vector<std::string> &tags) {
              for (const auto &tag : tags)
                if (std::find(t.Tags.begin(), t.Tags.end(), tag) !=
                    t.Tags.end())
                  return true;
              return false;
            };
            // --exclude-tag wins over --tag.
            return !has(ExcludedTags) &&
                   (IncludedTags.empty() || has(IncludedTags));
          });
    }

    if (!WorkerPaths.empty()) {
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return WorkerPaths.count(path) > 0;
      });
    }

    if (!ExactPath.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return path == ExactPath;
      });
    }

    // With nothing in the cache, --failed-first-only has nothing to narrow
    // down to, so it runs everything (like pytest's --last-failed).
    if (FailedOnly && !failedBefore.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [&failedBefore](const std::string &p) {
        return failedBefore.count(p) > 0;
      });
    }

    EmptyShard = false;
    if (ShardTotal > 0) {
      filtering = true;
      const bool hadTests = !Root.Tests.empty() || !Root.Children.empty();
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return shardOf(path, ShardTotal) == ShardIndex;
      });
      EmptyShard = hadTests && Root.Tests.empty() && Root.Children.empty();
    }
  }

  /// The tests runSuite would report, with the same focus rules.
  void collectTests(const utils::Suite &s, const std::string &prefix,
                    const std::string &file,
                    std::vector<ListedTest> &out) const {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant)
      return;
    const std::string path = utils::joinTestPath(prefix, s.Name);
    const std::string &suiteFile = s.File.empty() ? file : s.File;
    for (const auto &t : s.Tests) {
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed)
        continue;
      out.push_back({utils::joinTestPath(path, t.Name), suiteFile, t.Skipped,
                     HasFocus, t.Todo, t.ExpectFail, t.Tags});
    }
    for (const auto &c : s.Children)
      collectTests(c, path, suiteFile, out);
  }

  /// Give each test the tags of its describes, after its own, once each.
  static void resolveTags(utils::Suite &s,
                          const std::vector<std::string> &inherited) {
    std::vector<std::string> tags = inherited;
    const auto merge = [](std::vector<std::string> &into,
                          const std::vector<std::string> &from) {
      for (const auto &tag : from)
        if (std::find(into.begin(), into.end(), tag) == into.end())
          into.push_back(tag);
    };
    merge(tags, s.Tags);
    for (auto &t : s.Tests)
      merge(t.Tags, tags);
    for (auto &c : s.Children)
      resolveTags(c, tags);
  }

  bool matchesFilter(const std::string &path) const {
    if (FilterIsRegex)
      return std::regex_search(path, FilterRegex);
    return path.find(FilterPattern) != std::string::npos;
  }

  /// Remove every test whose full path `keep` rejects, and the suites left
  /// empty by that. Returns the number of tests removed. Runs before dryRun
  /// so that focus (`.only`) is resolved among the surviving tests only.
  int applyFilter(utils::Suite &s, const std::string &prefix,
                  const std::function<bool(const std::string &)> &keep) {
    return applyTestFilter(
        s, prefix, [&keep](const std::string &path, const utils::TestCase &) {
          return keep(path);
        });
  }

  /// applyFilter with the test too, for its tags.
  int applyTestFilter(
      utils::Suite &s, const std::string &prefix,
      const std::function<bool(const std::string &, const utils::TestCase &)>
          &keep) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    int excluded = 0;

    std::vector<utils::TestCase> keptTests;
    for (auto &t : s.Tests) {
      if (keep(utils::joinTestPath(path, t.Name), t))
        keptTests.push_back(std::move(t));
      else
        ++excluded;
    }
    s.Tests = std::move(keptTests);

    std::vector<utils::Suite> keptChildren;
    for (auto &c : s.Children) {
      excluded += applyTestFilter(c, path, keep);
      if (!c.Tests.empty() || !c.Children.empty())
        keptChildren.push_back(std::move(c));
    }
    s.Children = std::move(keptChildren);

    return excluded;
  }

  static bool containsFailure(const utils::Suite &s, const std::string &prefix,
                              const std::set<std::string> &failed) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    for (const auto &t : s.Tests) {
      if (failed.count(utils::joinTestPath(path, t.Name)) > 0)
        return true;
    }
    for (const auto &c : s.Children) {
      if (containsFailure(c, path, failed))
        return true;
    }
    return false;
  }

  /// Reorder the tree in place: tests (and describe blocks holding tests)
  /// that failed last time come first, in registration order; everything else
  /// is shuffled when `shuffler` is given. Hooks of the same kind within a
  /// suite are shuffled too. Does nothing to a suite's own hooks without a
  /// shuffler.
  void orderTree(utils::Suite &s, const std::string &prefix,
                 const std::set<std::string> &failed,
                 utils::Shuffler *shuffler) {
    const std::string path = utils::joinTestPath(prefix, s.Name);

    if (shuffler != nullptr) {
      shuffler->shuffle(s.BeforeAll);
      shuffler->shuffle(s.AfterAll);
      shuffler->shuffle(s.BeforeEach);
      shuffler->shuffle(s.AfterEach);
    }

    utils::orderItems(
        s.Tests,
        [&](const utils::TestCase &t) {
          return failed.count(utils::joinTestPath(path, t.Name)) > 0;
        },
        shuffler);
    utils::orderItems(
        s.Children,
        [&](const utils::Suite &c) { return containsFailure(c, path, failed); },
        shuffler);

    for (auto &c : s.Children)
      orderTree(c, path, failed, shuffler);
  }

  std::string currentPath() const {
    std::string path;
    for (const auto &name : PathStack)
      path = utils::joinTestPath(path, name);
    return path;
  }

  void dryRun(utils::Suite &s) {
    if (s.Focussed) {
      HasFocus = true;
    }

    for (auto &child : s.Children) {
      dryRun(child);

      if (child.Focussed || child.HasFocussedDescendant) {
        s.HasFocussedDescendant = true;
      }
    }

    for (auto &test : s.Tests) {
      if (test.Focussed) {
        HasFocus = true;
        s.HasFocussedDescendant = true;
        s.Focussed = false;
      }
    }
  }
};

namespace detail {

inline std::chrono::milliseconds asyncWaitLimit() {
  const auto timeout = Runner::instance().currentTimeout();
  return timeout.count() > 0 ? timeout : DefaultAsyncWait;
}

inline std::optional<std::string> matchSnapshot(const std::string &value,
                                                const std::string &name,
                                                const SourceLocation &where) {
  return Runner::instance().matchSnapshot(value, name, where);
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_RUNNER_HPP
