#ifndef CEST_REPORTERS_RECORD_REPORTER_HPP
#define CEST_REPORTERS_RECORD_REPORTER_HPP

/**
 * @file cest/reporters/record_reporter.hpp
 * @brief RecordReporter: the base of the reporters that write their report
 * at the end of the run.
 */

#include "cest/reporters/i_reporter.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <optional>
#include <ostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace cest {

namespace detail {

/// @brief Escapes `text` for the inside of a JSON string literal.
/// @param text Any text.
/// @return It with quotes, backslashes and control characters escaped.
inline std::string jsonEscape(const std::string &text) {
  static const char Hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else if (c == '\t') {
      out += "\\t";
    } else if (byte < 0x20) {
      out += "\\u00";
      out += Hex[byte >> 4];
      out += Hex[byte & 0xF];
    } else {
      out += c;
    }
  }
  return out;
}

} // namespace detail

namespace reporters {

/**
 * @brief The base of the reporters that write their report once, at the
 *        end of the run (github, json, tap): it records every test and
 *        hook error, then hands them to write().
 *
 * The report goes to a file when one is given, else to standard output.
 */
class RecordReporter : public IReporter {
public:
  /// @brief How a recorded test (or hook) ended.
  enum class Status {
    Passed,   ///< The test passed.
    Failed,   ///< The test failed.
    Skipped,  ///< The test did not run.
    Todo,     ///< An `it.todo` test.
    Crashed,  ///< The test crashed.
    HookError ///< A hook threw; recorded as a test of its own.
  };

  /// @brief Where an assertion failed: the last `at <file>:<line>` line of a
  /// failure message.
  struct Location {
    std::string File; ///< The source file.
    long Line = 0;    ///< The line in it.
  };

  /// @brief One test, or one hook error, as it ended.
  struct Record {
    std::string Path; ///< "describe.it", or "describe.beforeAll" for a hook.
    std::string File; ///< The TEST_SUITE's source file; may be empty.
    Status Kind = Status::Passed;         ///< How it ended.
    std::chrono::nanoseconds Duration{0}; ///< Its time.
    std::string Message;           ///< Without its `at` line; empty for a pass.
    std::optional<Location> Where; ///< Where it failed, when known.
    int Attempts = 1;              ///< > 1: passed when retried (flaky).
  };

  /// @brief Writes to `path`, or to standard output when it is empty.
  /// @param path The report file; its directories are created.
  explicit RecordReporter(std::string path) : Path(std::move(path)) {}

  /// @brief Writes to a given stream (used by tests).
  /// @param stream The stream; it must outlive the reporter.
  explicit RecordReporter(std::ostream &stream) : Out(&stream) {}

  ~RecordReporter() override = default;

  /**
   * @brief Split the `at <file>:<line>` line off a failure message. The
   *        last such line wins: a soft failure list has one per entry, and
   *        the last is the hard failure, or the last soft one.
   * @param message A failure message.
   * @return The message without a trailing location line, and the location
   *         when there is one.
   */
  static std::pair<std::string, std::optional<Location>>
  splitLocation(const std::string &message) {
    std::size_t lineStart = 0;
    std::optional<Location> found;
    std::size_t foundStart = std::string::npos;
    std::size_t foundEnd = 0;
    while (lineStart <= message.size()) {
      std::size_t lineEnd = message.find('\n', lineStart);
      if (lineEnd == std::string::npos)
        lineEnd = message.size();
      std::size_t text = lineStart;
      while (text < lineEnd && message[text] == ' ')
        ++text;
      const std::string line = message.substr(text, lineEnd - text);
      const auto colon = line.rfind(':');
      if (line.rfind("at ", 0) == 0 && colon != std::string::npos &&
          colon > 3 && colon + 1 < line.size() &&
          line.find_first_not_of("0123456789", colon + 1) ==
              std::string::npos) {
        found = Location{line.substr(3, colon - 3),
                         std::stol(line.substr(colon + 1))};
        foundStart = lineStart;
        foundEnd = lineEnd;
      }
      lineStart = lineEnd + 1;
    }
    if (!found)
      return {message, std::nullopt};
    // Only a trailing location line is cut; one inside a soft failure list
    // stays where it is.
    if (foundEnd != message.size())
      return {message, found};
    std::string rest = message.substr(0, foundStart);
    if (!rest.empty() && rest.back() == '\n')
      rest.pop_back();
    return {rest, found};
  }

  void onFocussed() override {}

  void onBenchmark(const utils::BenchmarkResult &result) override {
    Benchmarks.push_back(result);
  }

  void onRunStart(uint64_t /*seed*/, bool /*passed*/) override {
    Records.clear();
    Benchmarks.clear();
    Names.clear();
    File.clear();
    Seed.reset();
    PendingAttempts = 1;
    StartTime = std::chrono::steady_clock::now();
  }

  void onRandomSeed(uint64_t seed) override { Seed = seed; }

  void onSuiteStart(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      File = suite.File;
      Names.clear();
      return;
    }
    Names.push_back(suite.Name);
  }

  void onSuiteEnd(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      File.clear();
      Names.clear();
      return;
    }
    if (!Names.empty())
      Names.pop_back();
  }

  void onTestPass(const utils::TestCase &test,
                  std::chrono::nanoseconds duration) override {
    Record &r = add(test.Name, Status::Passed, duration);
    r.Attempts = PendingAttempts;
    PendingAttempts = 1;
  }

  void onTestFail(const utils::TestCase &test, const std::string &err,
                  std::chrono::nanoseconds duration) override {
    addFailure(test.Name, Status::Failed, err, duration);
  }

  void onTestCrash(const utils::TestCase &test, const std::string &crash,
                   std::chrono::nanoseconds duration) override {
    addFailure(test.Name, Status::Crashed, "crashed: " + crash, duration);
  }

  void onTestSkip(const utils::TestCase &test) override {
    add(test.Name, Status::Skipped, std::chrono::nanoseconds{0});
  }

  void onTestTodo(const utils::TestCase &test) override {
    add(test.Name, Status::Todo, std::chrono::nanoseconds{0});
  }

  void onTestRetried(const utils::TestCase &, int attempts,
                     const std::string &) override {
    PendingAttempts = attempts;
  }

  void onHookError(const utils::Suite & /*suite*/, const std::string &hookName,
                   const std::string &message) override {
    addFailure(hookName, Status::HookError, hookName + " threw: " + message,
               std::chrono::nanoseconds{0});
  }

  void onRunEnd(int passed, int failed, int skipped) override {
    Elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - StartTime);
    std::ostringstream text;
    text.imbue(std::locale::classic());
    write(text, passed, failed, skipped);

    if (Out != nullptr) {
      *Out << text.str();
      Out->flush();
      return;
    }
    if (Path.empty()) {
      std::cout << text.str() << std::flush;
      return;
    }

    std::error_code ec;
    const std::filesystem::path target(Path);
    if (target.has_parent_path())
      std::filesystem::create_directories(target.parent_path(), ec);
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
      std::cerr << "cest: cannot open '" << Path << "' for writing the "
                << kind() << " report\n";
      return;
    }
    file << text.str();
  }

protected:
  /// @brief The report's name, for error messages.
  /// @return E.g. "json".
  virtual const char *kind() const = 0;

  /**
   * @brief Writes the whole report. records() holds every test, in run
   * order.
   * @param os Where to write it.
   * @param passed The tests that passed.
   * @param failed The tests that failed.
   * @param skipped The tests that did not run.
   */
  virtual void write(std::ostream &os, int passed, int failed, int skipped) = 0;

  /// @brief Every test and hook error of the run, in run order.
  /// @return The records.
  const std::vector<Record> &records() const { return Records; }
  /// @brief Every cest::bench of the run.
  /// @return The benchmarks, measured or skipped.
  const std::vector<utils::BenchmarkResult> &benchmarks() const {
    return Benchmarks;
  }
  /// @brief The seed of a randomized run.
  /// @return It, or empty when the order was not randomized.
  std::optional<uint64_t> seed() const { return Seed; }
  /// @brief The time from onRunStart to onRunEnd.
  /// @return The run's duration.
  std::chrono::nanoseconds elapsed() const { return Elapsed; }

private:
  Record &add(const std::string &name, Status kind,
              std::chrono::nanoseconds duration) {
    Record r;
    for (const auto &n : Names)
      r.Path += n + ".";
    r.Path += name;
    r.File = File;
    r.Kind = kind;
    r.Duration = duration;
    Records.push_back(std::move(r));
    return Records.back();
  }

  void addFailure(const std::string &name, Status kind,
                  const std::string &message,
                  std::chrono::nanoseconds duration) {
    Record &r = add(name, kind, duration);
    auto [text, where] = splitLocation(message);
    r.Message = std::move(text);
    r.Where = std::move(where);
  }

  std::string Path;
  std::ostream *Out = nullptr;
  std::vector<Record> Records;
  std::vector<utils::BenchmarkResult> Benchmarks;
  std::vector<std::string> Names;
  std::string File;
  std::optional<uint64_t> Seed;
  int PendingAttempts = 1;
  std::chrono::steady_clock::time_point StartTime;
  std::chrono::nanoseconds Elapsed{0};
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_RECORD_REPORTER_HPP
