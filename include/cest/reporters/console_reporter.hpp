#ifndef CEST_REPORTERS_CONSOLE_REPORTER_HPP
#define CEST_REPORTERS_CONSOLE_REPORTER_HPP

/**
 * @file cest/reporters/console_reporter.hpp
 * @brief ConsoleReporter: the default, Jest-style output.
 */

#include "cest/reporters/i_reporter.hpp"

#include "cest/utils/colors.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// tabulate is optional: it only draws the bordered summary of
// ConsoleReporter(true).
// - CEST_WITH_TABULATE uses it (CEST_USE_TABULATE is an older spelling).
// - CEST_NO_TABULATE leaves it out, even when it is on the include path.
// - With neither, it is used when <tabulate/table.hpp> can be included.
// The CMake option CEST_WITH_TABULATE always defines one of the two, so a
// CMake build never depends on what happens to be on the include path.
#if defined(CEST_WITH_TABULATE) || defined(CEST_USE_TABULATE)
#define CEST_HAS_TABULATE 1
#elif defined(CEST_NO_TABULATE)
#define CEST_HAS_TABULATE 0
#elif defined(__has_include)
#if __has_include(<tabulate/table.hpp>)
#define CEST_HAS_TABULATE 1
#else
#define CEST_HAS_TABULATE 0
#endif
#else
#define CEST_HAS_TABULATE 0
#endif

/// @def CEST_HAS_TABULATE
/// @brief 1 when ConsoleReporter(true) can draw its summary with tabulate.

#if CEST_HAS_TABULATE
#include <tabulate/table.hpp>
#endif

namespace cest {

namespace detail {

/// @brief One test's duration, for --slowest.
struct SlowRecord {
  std::chrono::nanoseconds Duration{0}; ///< Its slowest run.
  std::string Path;                     ///< describe.describe.it
  std::string File;                     ///< The source file of its TEST_SUITE.
};

/**
 * @brief The slowest tests, slowest first; ties by file, then path.
 * @param records Every test's duration.
 * @param count How many to keep.
 * @return The `count` slowest of `records`.
 */
inline std::vector<SlowRecord> rankSlowest(std::vector<SlowRecord> records,
                                           std::size_t count) {
  std::sort(records.begin(), records.end(),
            [](const SlowRecord &a, const SlowRecord &b) {
              if (a.Duration != b.Duration)
                return a.Duration > b.Duration;
              if (a.File != b.File)
                return a.File < b.File;
              return a.Path < b.Path;
            });
  if (records.size() > count)
    records.resize(count);
  return records;
}

/**
 * @brief The --slowest list, one line per test, the paths aligned.
 * @param ranked The tests, from rankSlowest().
 * @return E.g. `   1.204 s  network.downloads the index  tests/net.cpp`.
 */
inline std::string formatSlowest(const std::vector<SlowRecord> &ranked) {
  std::size_t width = 0;
  for (const auto &r : ranked)
    width = (std::max)(width, r.Path.size());
  std::string out;
  for (const auto &r : ranked) {
    char seconds[32];
    std::snprintf(seconds, sizeof seconds, "%8.3f s",
                  std::chrono::duration<double>(r.Duration).count());
    out += std::string("  ") + seconds + "  " + r.Path +
           std::string(width - r.Path.size(), ' ') + "  " + r.File + "\n";
  }
  return out;
}

} // namespace detail

namespace reporters {

/**
 * @brief The default reporter: a Jest-style tree of each file's tests with
 * their durations, the failures, then the totals.
 *
 * With more than one file, passing tests are left out of the tree
 * (autoCompact). NO_COLOR turns the colors off.
 */
class ConsoleReporter : public IReporter {
public:
  /**
   * @brief Prints to standard output.
   * @param useTable    If true, the final summary block is rendered as a
   *                    tabulate table with borders. Otherwise, or when Cest
   *                    is built without tabulate (CEST_HAS_TABULATE is 0),
   *                    it uses Jest's plain column-aligned format.
   * @param autoCompact If true (default), when more than one test file ran
   *                    we omit passing tests from the per-file detail. Set
   *                    to false to always show every test.
   */
  explicit ConsoleReporter(bool useTable = false, bool autoCompact = true)
      : UseTable(useTable), AutoCompact(autoCompact) {}

  ~ConsoleReporter() override = default;

  /**
   * @brief Highlight in yellow the duration of every test slower than this
   *        threshold. A threshold of 0 (the default) disables highlighting.
   * @param threshold The duration above which a test is slow.
   */
  void setSlowThreshold(std::chrono::milliseconds threshold) {
    SlowThreshold = threshold;
  }

  /**
   * @brief After the summary, list the `count` slowest tests (0, the
   *        default, lists none). With --repeat, a test counts with its
   *        slowest run so far.
   * @param count How many tests (and beforeAll / afterAll hooks) to list.
   */
  void setSlowest(std::size_t count) { Slowest = count; }

  void onFocussed() override {
    std::cout << "\n"
              << utils::italic() << utils::gray()
              << "Focus mode activated. Do not forget to turn it off"
              << utils::reset() << "\n";
  }

  void onHookTimed(const HookTiming &timing) override {
    if (Slowest == 0)
      return;
    const std::string path =
        (timing.Path.empty() ? std::string("(top level)") : timing.Path) +
        " (" + timing.Hook + ")";
    auto &slot = HookDurations[{timing.File, path}];
    if (slot.Path.empty() || timing.Duration > slot.Duration)
      slot = {timing.Duration, path, timing.File};
  }

  void onBenchmark(const utils::BenchmarkResult &result) override {
    Benchmarks.push_back(result);
  }

  void onRunStart(uint64_t /*seed*/, bool /*passed*/) override {
    StartTime = std::chrono::steady_clock::now();
    Benchmarks.clear();
    FilesPassed = FilesFailed = 0;
    FilterActive = false;
    Excluded = 0;
    Snapshots = utils::SnapshotSummary();
    Files.clear();
    Failures.clear();
    HookErrors.clear();
  }

  void onSuiteStart(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      Files.emplace_back();
      Files.back().Path = suite.File;
      NodeStack.clear();
      NodeStack.push_back(&Files.back().Tree);
      InTestSuiteFile = true;
      return;
    }

    if (!InTestSuiteFile)
      return;

    auto child = std::make_unique<Node>();
    child->Kind = NodeKind::Describe;
    child->Name = suite.Name;
    child->Skipped = suite.Skipped;
    Node *raw = child.get();
    NodeStack.back()->Children.push_back(std::move(child));
    NodeStack.push_back(raw);
  }

  void onSuiteEnd(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      InTestSuiteFile = false;
      NodeStack.clear();
      bool fileFailed =
          Files.back().FailedCount > 0 || Files.back().HookErrorCount > 0;
      if (fileFailed)
        ++FilesFailed;
      else
        ++FilesPassed;
      return;
    }

    if (!InTestSuiteFile)
      return;

    if (NodeStack.size() > 1)
      NodeStack.pop_back();
  }

  void onTestRetried(const utils::TestCase &, int attempts,
                     const std::string &) override {
    PendingAttempts = attempts;
  }

  void onTestPass(const utils::TestCase &test,
                  std::chrono::nanoseconds duration) override {
    const int attempts = PendingAttempts;
    PendingAttempts = 1;
    if (!InTestSuiteFile)
      return;
    auto leaf = std::make_unique<Node>();
    leaf->Kind = NodeKind::TestPass;
    leaf->Name = test.Name;
    leaf->Duration = duration;
    leaf->Attempts = attempts;
    NodeStack.back()->Children.push_back(std::move(leaf));
    ++Files.back().PassedCount;
    recordDuration(test, duration);
  }

  void onTestFail(const utils::TestCase &test, const std::string &err,
                  std::chrono::nanoseconds duration) override {
    if (!InTestSuiteFile)
      return;
    auto leaf = std::make_unique<Node>();
    leaf->Kind = NodeKind::TestFail;
    leaf->Name = test.Name;
    leaf->Message = err;
    leaf->Duration = duration;
    NodeStack.back()->Children.push_back(std::move(leaf));
    ++Files.back().FailedCount;
    recordDuration(test, duration);

    Failures.push_back({Files.back().Path, test.Name, err});
  }

  void onTestSkip(const utils::TestCase &test) override {
    if (!InTestSuiteFile)
      return;
    auto leaf = std::make_unique<Node>();
    leaf->Kind = NodeKind::TestSkip;
    leaf->Name = test.Name;
    NodeStack.back()->Children.push_back(std::move(leaf));
    ++Files.back().SkippedCount;
  }

  void onTestTodo(const utils::TestCase &test) override {
    ++TodoCount;
    if (!InTestSuiteFile)
      return;
    auto leaf = std::make_unique<Node>();
    leaf->Kind = NodeKind::TestTodo;
    leaf->Name = test.Name;
    NodeStack.back()->Children.push_back(std::move(leaf));
    ++Files.back().SkippedCount; // Shown even in compact mode.
  }

  void onHookError(const utils::Suite &suite, const std::string &hookName,
                   const std::string &message) override {
    if (!InTestSuiteFile)
      return;
    auto leaf = std::make_unique<Node>();
    leaf->Kind = NodeKind::HookError;
    leaf->Name = hookName;
    leaf->Message = message;
    leaf->SuiteName = suite.Name;
    NodeStack.back()->Children.push_back(std::move(leaf));
    ++Files.back().HookErrorCount;

    HookErrors.push_back({Files.back().Path, suite.Name, hookName, message});
  }

  void onRandomSeed(uint64_t seed) override {
    std::cout << utils::gray() << "Random seed: " << seed << utils::reset()
              << "\n";
  }

  void onFiltered(int excluded) override {
    FilterActive = true;
    Excluded = excluded;
  }

  void onSnapshots(const utils::SnapshotSummary &summary) override {
    Snapshots = summary;
  }

  void onRunEnd(int passed, int failed, int skipped) override {
    auto end = std::chrono::steady_clock::now();
    auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(end - StartTime)
            .count();

    bool compact = AutoCompact && Files.size() > 1;

    for (const auto &file : Files) {
      printBanner(file);

      if (compact && file.FailedCount == 0 && file.SkippedCount == 0 &&
          file.HookErrorCount == 0) {
        continue;
      }
      for (const auto &child : file.Tree.Children) {
        renderNode(*child, /*depth=*/0, compact);
      }
    }

    if (!Failures.empty() || !HookErrors.empty()) {
      std::cout << "\n"
                << utils::bold() << "Summary of all failing tests"
                << utils::reset() << "\n";
      for (const auto &f : Failures) {
        std::cout << "\n"
                  << utils::red() << utils::bold() << "  \xE2\x97\x8F "
                  << f.File << " > " << f.TestName << utils::reset() << "\n";
        printMessage(std::cout, f.Message, 2);
      }
      for (const auto &h : HookErrors) {
        std::cout << "\n"
                  << utils::red() << utils::bold() << "  \xE2\x97\x8F "
                  << h.File << " > " << h.HookName
                  << (h.SuiteName.empty() ? "" : " in \"" + h.SuiteName + "\"")
                  << utils::reset() << "\n";
        printMessage(std::cout, h.Message, 2);
      }
    }

    if (!Snapshots.ObsoleteNames.empty()) {
      std::cout << "\n"
                << utils::yellow() << utils::bold()
                << Snapshots.ObsoleteNames.size()
                << " obsolete snapshot(s), not used by any test; "
                   "--update-snapshots (-u) removes them:"
                << utils::reset() << "\n";
      for (const auto &name : Snapshots.ObsoleteNames)
        std::cout << "  " << utils::yellow() << "\xE2\x80\xA2 " << name
                  << utils::reset() << "\n";
    }

    std::cout << "\n";

    if (UseTable) {
      printSummaryTable(passed, failed, skipped, elapsed);
    } else {
      printSummaryJestStyle(passed, failed, skipped, elapsed);
    }

    std::cout << "Ran all test suites." << std::endl;

    printBenchmarks();

    if (Slowest > 0 && !Durations.empty()) {
      std::vector<detail::SlowRecord> records;
      records.reserve(Durations.size());
      for (const auto &entry : Durations)
        records.push_back(entry.second);
      const auto ranked = detail::rankSlowest(std::move(records), Slowest);
      std::cout << "\n"
                << utils::bold() << "Slowest " << ranked.size() << " test"
                << (ranked.size() == 1 ? "" : "s") << ":" << utils::reset()
                << "\n"
                << detail::formatSlowest(ranked) << std::flush;
    }

    if (Slowest > 0 && !HookDurations.empty()) {
      std::vector<detail::SlowRecord> records;
      records.reserve(HookDurations.size());
      for (const auto &entry : HookDurations)
        records.push_back(entry.second);
      const auto ranked = detail::rankSlowest(std::move(records), Slowest);
      std::cout << "\n"
                << utils::bold() << "Slowest " << ranked.size()
                << " beforeAll / afterAll hook"
                << (ranked.size() == 1 ? "" : "s") << ":" << utils::reset()
                << "\n"
                << detail::formatSlowest(ranked) << std::flush;
    }
  }

private:
  enum class NodeKind {
    Describe,
    TestPass,
    TestFail,
    TestSkip,
    TestTodo,
    HookError
  };

  struct Node {
    NodeKind Kind = NodeKind::Describe;
    std::string Name;
    std::string Message;
    std::string SuiteName;
    std::chrono::nanoseconds Duration{0};
    int Attempts = 1; ///< > 1: passed only when retried (flaky).
    bool Skipped = false;
    std::vector<std::unique_ptr<Node>> Children;
  };

  struct FileRecord {
    std::string Path;
    Node Tree;
    int PassedCount = 0;
    int FailedCount = 0;
    int SkippedCount = 0;
    int HookErrorCount = 0;
  };

  struct FailureRecord {
    std::string File;
    std::string TestName;
    std::string Message;
  };

  struct HookErrorRecord {
    std::string File;
    std::string SuiteName;
    std::string HookName;
    std::string Message;
  };

  bool UseTable = false;
  bool AutoCompact = true;
  std::chrono::milliseconds SlowThreshold{0};
  std::size_t Slowest = 0;
  std::vector<utils::BenchmarkResult> Benchmarks;

  void printBenchmarks() {
    if (Benchmarks.empty())
      return;
    std::size_t skipped = 0;
    std::cout << "\n"
              << utils::bold() << "Benchmarks:" << utils::reset() << "\n";
    for (const auto &b : Benchmarks) {
      if (b.Skipped) {
        ++skipped;
        std::cout << "  " << utils::gray() << "\xE2\x97\x8B " << b.Name << " ("
                  << b.TestPath << ")" << utils::reset() << "\n";
      } else {
        std::cout << "  " << utils::formatBenchmark(b) << "\n";
      }
    }
    if (skipped > 0)
      std::cout << "  " << utils::gray() << skipped
                << " skipped; run with --benchmark to measure "
                << (skipped == 1 ? "it" : "them") << utils::reset() << "\n";
    std::cout << std::flush;
  }
  /// For --slowest: each test's slowest duration, by file and path. Kept
  /// across the runs of --repeat.
  std::map<std::pair<std::string, std::string>, cest::detail::SlowRecord>
      Durations;
  /// The same for the beforeAll and afterAll hooks of each suite, by file
  /// and "path (hook)".
  std::map<std::pair<std::string, std::string>, cest::detail::SlowRecord>
      HookDurations;

  void recordDuration(const utils::TestCase &test,
                      std::chrono::nanoseconds duration) {
    if (Slowest == 0)
      return;
    std::string path;
    for (std::size_t i = 1; i < NodeStack.size(); ++i)
      path += NodeStack[i]->Name + ".";
    path += test.Name;
    auto &slot = Durations[{Files.back().Path, path}];
    if (slot.Path.empty() || duration > slot.Duration)
      slot = {duration, path, Files.back().Path};
  }

  std::vector<FileRecord> Files;
  std::vector<Node *> NodeStack;
  bool InTestSuiteFile = false;

  int FilesPassed = 0;
  int FilesFailed = 0;
  bool FilterActive = false;
  int Excluded = 0;
  utils::SnapshotSummary Snapshots;
  int PendingAttempts = 1; ///< From onTestRetried, for the next pass.
  int TodoCount = 0;       ///< it.todo tests, apart from the skipped ones.
  std::chrono::steady_clock::time_point StartTime;

  std::vector<FailureRecord> Failures;
  std::vector<HookErrorRecord> HookErrors;

  static void indent(std::ostream &os, int n) {
    for (int i = 0; i < n; ++i)
      os << "  ";
  }

  /// Print `message` in red, every line indented by `levels`, so that the
  /// lines after the first (a diff, `at <file>:<line>`) stay under their
  /// test. With `firstLineIndented` false, the first line continues the line
  /// already started.
  static void printMessage(std::ostream &os, const std::string &message,
                           int levels, bool firstLineIndented = true) {
    std::size_t start = 0;
    bool first = true;
    while (true) {
      const std::size_t end = message.find('\n', start);
      if (!first || firstLineIndented)
        indent(os, levels);
      os << utils::red()
         << message.substr(start, end == std::string::npos ? std::string::npos
                                                           : end - start)
         << utils::reset() << "\n";
      if (end == std::string::npos)
        break;
      start = end + 1;
      first = false;
    }
  }

  static bool subtreeHasNonPass(const Node &n) {
    if (n.Kind == NodeKind::TestFail || n.Kind == NodeKind::TestSkip ||
        n.Kind == NodeKind::HookError)
      return true;
    for (const auto &c : n.Children) {
      if (subtreeHasNonPass(*c))
        return true;
    }
    return false;
  }

  void renderNode(const Node &n, int depth, bool compact) const {
    switch (n.Kind) {
    case NodeKind::Describe: {

      if (compact && !subtreeHasNonPass(n))
        return;

      if (!n.Name.empty()) {
        indent(std::cout, depth + 1);
        if (n.Skipped) {
          std::cout << utils::bold() << utils::yellow() << n.Name
                    << utils::reset() << "\n";
        } else {
          std::cout << utils::bold() << n.Name << utils::reset() << "\n";
        }
      }
      int childDepth = n.Name.empty() ? depth : depth + 1;
      for (const auto &c : n.Children)
        renderNode(*c, childDepth, compact);
      break;
    }
    case NodeKind::TestPass: {
      if (compact)
        return;
      indent(std::cout, depth + 1);
      std::cout << utils::green() << "\xE2\x9C\x93 " << utils::reset()
                << n.Name;
      appendDuration(std::cout, n.Duration);
      if (n.Attempts > 1)
        std::cout << " " << utils::yellow() << "(flaky: passed on attempt "
                  << n.Attempts << ")" << utils::reset();
      std::cout << "\n";
      break;
    }
    case NodeKind::TestFail: {
      indent(std::cout, depth + 1);
      std::cout << utils::red() << "\xE2\x9C\x97 " << utils::reset() << n.Name;
      appendDuration(std::cout, n.Duration);
      std::cout << "\n";
      printMessage(std::cout, n.Message, depth + 2);
      break;
    }
    case NodeKind::TestSkip: {
      indent(std::cout, depth + 1);
      std::cout << utils::yellow() << "\xE2\x97\x8B " << utils::reset()
                << utils::gray() << "skipped " << n.Name << utils::reset()
                << "\n";
      break;
    }
    case NodeKind::TestTodo: {
      indent(std::cout, depth + 1);
      std::cout << utils::magenta() << "\xE2\x9C\x8E " << utils::reset()
                << utils::gray() << "todo " << n.Name << utils::reset() << "\n";
      break;
    }
    case NodeKind::HookError: {
      indent(std::cout, depth + 1);
      std::cout << utils::red() << n.Name << " threw"
                << (n.SuiteName.empty() ? "" : " in \"" + n.SuiteName + "\"")
                << ": " << utils::reset();
      printMessage(std::cout, n.Message, depth + 2,
                   /*firstLineIndented=*/false);
      break;
    }
    }
  }

  void printBanner(const FileRecord &file) const {
    bool failed = file.FailedCount > 0 || file.HookErrorCount > 0;
    if (failed) {
      std::cout << utils::bold() << utils::black() << utils::bgRed() << " FAIL "
                << utils::reset() << " " << utils::bold() << file.Path
                << utils::reset() << "\n";
    } else {
      std::cout << utils::bold() << utils::black() << utils::bgGreen()
                << " PASS " << utils::reset() << " " << utils::bold()
                << file.Path << utils::reset() << "\n";
    }
  }

  void appendDuration(std::ostream &os,
                      std::chrono::nanoseconds duration) const {
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(duration);
    const bool slow = SlowThreshold.count() > 0 && ms > SlowThreshold;

    os << " " << (slow ? utils::yellow() : utils::gray()) << "(";
    if (ms.count() < 1)
      os << "<1";
    else
      os << ms.count();
    os << " ms)" << utils::reset();
  }

  void printSummaryJestStyle(int passed, int failed, int skipped,
                             long long elapsedMs) {
    std::cout << utils::bold() << "Test Suites: " << utils::reset();
    if (FilesFailed)
      std::cout << utils::red() << utils::bold() << FilesFailed << " failed"
                << utils::reset() << ", ";
    if (FilesPassed)
      std::cout << utils::green() << utils::bold() << FilesPassed << " passed"
                << utils::reset() << ", ";
    std::cout << (FilesPassed + FilesFailed) << " total\n";

    std::cout << utils::bold() << "Tests:       " << utils::reset();
    if (failed)
      std::cout << utils::red() << utils::bold() << failed << " failed"
                << utils::reset() << ", ";
    if (skipped)
      std::cout << utils::yellow() << utils::bold() << skipped << " skipped"
                << utils::reset() << ", ";
    if (TodoCount)
      std::cout << utils::magenta() << utils::bold() << TodoCount << " todo"
                << utils::reset() << ", ";
    if (passed)
      std::cout << utils::green() << utils::bold() << passed << " passed"
                << utils::reset() << ", ";
    std::cout << (passed + failed + skipped + TodoCount) << " total\n";

    if (FilterActive) {
      std::cout << utils::bold() << "Filtered:    " << utils::reset()
                << Excluded << " tests excluded\n";
    }

    std::cout << utils::bold() << "Snapshots:   " << utils::reset()
              << utils::formatSnapshotSummary(Snapshots) << "\n";

    double seconds = static_cast<double>(elapsedMs) / 1000.0;
    long long estimated = static_cast<long long>(seconds + 0.999);
    if (estimated < 1)
      estimated = 1;
    std::cout << utils::bold() << "Time:        " << utils::reset()
              << std::fixed << std::setprecision(3) << seconds << " s"
              << ", estimated " << estimated << " s\n";
  }

  void printSummaryTable(int passed, int failed, int skipped,
                         long long elapsedMs) {
#if CEST_HAS_TABULATE
    tabulate::Table t;
    t.add_row({"Metric", "Value"});

    {
      std::ostringstream os;
      if (FilesFailed)
        os << FilesFailed << " failed, ";
      if (FilesPassed)
        os << FilesPassed << " passed, ";
      os << (FilesPassed + FilesFailed) << " total";
      t.add_row({"Test Suites", os.str()});
    }
    {
      std::ostringstream os;
      if (failed)
        os << failed << " failed, ";
      if (skipped)
        os << skipped << " skipped, ";
      if (TodoCount)
        os << TodoCount << " todo, ";
      if (passed)
        os << passed << " passed, ";
      os << (passed + failed + skipped + TodoCount) << " total";
      t.add_row({"Tests", os.str()});
    }
    if (FilterActive)
      t.add_row({"Filtered", std::to_string(Excluded) + " tests excluded"});
    t.add_row({"Snapshots", utils::formatSnapshotSummary(Snapshots)});
    {
      std::ostringstream os;
      os << std::fixed << std::setprecision(3)
         << (static_cast<double>(elapsedMs) / 1000.0) << " s";
      t.add_row({"Time", os.str()});
    }

    t.format().border_color(tabulate::Color::grey);
    t[0].format()
        .font_style({tabulate::FontStyle::bold})
        .font_color(tabulate::Color::white);

    std::cout << t << "\n";
#else
    printSummaryJestStyle(passed, failed, skipped, elapsedMs);
#endif
  }
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_CONSOLE_REPORTER_HPP