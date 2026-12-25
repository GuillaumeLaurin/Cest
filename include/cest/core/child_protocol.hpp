#ifndef CEST_CORE_CHILD_PROTOCOL_HPP
#define CEST_CORE_CHILD_PROTOCOL_HPP

/**
 * @file cest/core/child_protocol.hpp
 * @brief What a child process (--isolate, -j, a death test) writes on its
 * standard output for its parent, and how the parent reads it back.
 */

#include "cest/reporters/i_reporter.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cest {

namespace detail {

/// Start of a result line an --isolate child writes on stdout.
inline constexpr std::string_view ChildMarker = "@@cest-child@@ ";

/// `\`, newlines and carriage returns escaped, so a message fits on one
/// marker line.
/// @param text Any text.
/// @return It escaped.
inline std::string escapeChildText(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '\\')
      out += "\\\\";
    else if (c == '\n')
      out += "\\n";
    else if (c == '\r')
      out += "\\r";
    else
      out += c;
  }
  return out;
}

/// @brief Undoes escapeChildText().
/// @param text Escaped text.
/// @return The original text.
inline std::string unescapeChildText(const std::string &text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\\' || i + 1 == text.size()) {
      out += text[i];
      continue;
    }
    const char next = text[++i];
    out += next == 'n' ? '\n' : next == 'r' ? '\r' : next;
  }
  return out;
}

/// One result line: `@@cest-child@@ <status> <escaped payload>`, on a line
/// of its own.
/// @param status passed, failed, hook, snapshot, ...
/// @param payload Its data, escaped here.
/// @return The line, with a newline before and after.
inline std::string childMarker(const std::string &status,
                               const std::string &payload = std::string()) {
  return "\n" + std::string(ChildMarker) + status + " " +
         escapeChildText(payload) + "\n";
}

/// What an --isolate child reported, and the rest of its output.
struct ChildReport {
  std::string Status;  ///< passed, failed, skipped, crashed, or empty.
  std::string Message; ///< Failure message or crash name.
  /// The hooks that threw: their name and message.
  std::vector<std::pair<std::string, std::string>> HookErrors;
  std::string Output;        ///< Everything else the child printed.
  long long DurationNs = -1; ///< The test's own time, -1 = not reported.
  int Attempts = 1;          ///< Runs it took (--retries).
  std::string FirstFailure;  ///< Of a test that passed when retried.
  /// What the test's snapshots did, for the parent to record: status,
  /// file, test, name and value, separated by `\x1f`.
  std::vector<std::string> Snapshots;
  std::vector<std::string> Benchmarks; ///< See utils::encodeBenchmark.
  std::vector<std::string> HookTimes;  ///< See encodeHookTiming.
};

/// @brief `hook`, nanoseconds, file and path, separated by `\x1f`: the
/// payload of a child's "hooktime" marker.
/// @param timing A hook's duration.
/// @return The payload.
inline std::string encodeHookTiming(const reporters::HookTiming &timing) {
  return timing.Hook + '\x1f' + std::to_string(timing.Duration.count()) +
         '\x1f' + timing.File + '\x1f' + timing.Path;
}

/// @brief Undoes encodeHookTiming().
/// @param text The payload.
/// @param timing Receives the hook's duration.
/// @return False when the payload is malformed.
inline bool decodeHookTiming(const std::string &text,
                             reporters::HookTiming &timing) {
  const auto a = text.find('\x1f');
  const auto b = a == std::string::npos ? a : text.find('\x1f', a + 1);
  const auto c = b == std::string::npos ? b : text.find('\x1f', b + 1);
  if (c == std::string::npos)
    return false;
  const std::string ns = text.substr(a + 1, b - a - 1);
  if (ns.empty() || ns.find_first_not_of("0123456789") != std::string::npos)
    return false;
  timing.Hook = text.substr(0, a);
  timing.Duration = std::chrono::nanoseconds(std::stoll(ns));
  timing.File = text.substr(b + 1, c - b - 1);
  timing.Path = text.substr(c + 1);
  return true;
}

/// @brief Reads what an --isolate child or a -j worker printed.
/// @param output Its whole standard output.
/// @return Its marker lines, decoded, and the rest of its output.
inline ChildReport parseChildOutput(const std::string &output) {
  ChildReport report;
  std::size_t start = 0;
  while (start <= output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    std::string line = output.substr(start, end - start);
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.rfind(ChildMarker, 0) == 0) {
      const std::string rest = line.substr(ChildMarker.size());
      const auto space = rest.find(' ');
      const std::string status = rest.substr(0, space);
      const std::string payload =
          space == std::string::npos
              ? ""
              : unescapeChildText(rest.substr(space + 1));
      if (status == "retried") {
        const auto split = payload.find(' ');
        report.Attempts = std::atoi(payload.substr(0, split).c_str());
        report.FirstFailure =
            split == std::string::npos ? "" : payload.substr(split + 1);
      } else if (status == "snapshot") {
        report.Snapshots.push_back(payload);
      } else if (status == "bench") {
        report.Benchmarks.push_back(payload);
      } else if (status == "hooktime") {
        report.HookTimes.push_back(payload);
      } else if (status == "time") {
        report.DurationNs = std::strtoll(payload.c_str(), nullptr, 10);
      } else if (status == "begin") {
        // A -j worker's test boundary; see splitWorkerOutput.
      } else if (status == "hook") {
        const auto split = payload.find(' ');
        report.HookErrors.emplace_back(
            payload.substr(0, split),
            split == std::string::npos ? "" : payload.substr(split + 1));
      } else if (report.Status.empty() || status == "crashed" ||
                 (status == "failed" && report.Status == "passed")) {
        // A crash or a failure wins over an earlier pass (a test name
        // defined twice runs twice).
        report.Status = status;
        report.Message = payload;
      }
    } else if (!line.empty()) {
      report.Output += line + "\n";
    }
    start = end + 1;
  }
  return report;
}

/// @brief The child's own output, to append to a failure message.
/// @param output What it printed, markers excluded.
/// @return Indented lines; empty when it printed nothing.
inline std::string childOutputSuffix(const std::string &output) {
  if (output.find_first_not_of(" \t\n") == std::string::npos)
    return std::string();
  std::string out = "\n  output of the isolated process:";
  std::size_t start = 0;
  while (start < output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    out += "\n    " + output.substr(start, end - start);
    start = end + 1;
  }
  return out;
}

/// A -j worker's output, cut at its `begin <path>` lines: the text of each
/// test, in the order they ran. The errors of beforeAll and beforeEach
/// hooks go with the test that follows them; the others, with the test
/// before them.
struct WorkerOutput {
  /// The path and the text of each test that began.
  std::vector<std::pair<std::string, std::string>> Tests;
  /// Before-hook errors after the last test began: they belong to the
  /// next test, which did not begin (the worker crashed in that hook).
  std::string Trailing;
};

/// @brief Cuts a -j worker's output test by test.
/// @param output Its whole standard output.
/// @return The text of each test, and the trailing hook errors.
inline WorkerOutput splitWorkerOutput(const std::string &output) {
  WorkerOutput result;
  auto &tests = result.Tests;
  std::string pending; // Before the first test, or before-hook errors.
  const std::string begin = std::string(ChildMarker) + "begin ";
  const std::string hook = std::string(ChildMarker) + "hook before";
  std::size_t start = 0;
  while (start < output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    std::string line = output.substr(start, end - start);
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    start = end + 1;
    if (line.rfind(begin, 0) == 0) {
      tests.emplace_back(unescapeChildText(line.substr(begin.size())), pending);
      pending.clear();
    } else if (tests.empty() || line.rfind(hook, 0) == 0) {
      pending += line + "\n";
    } else {
      tests.back().second += line + "\n";
    }
  }
  if (tests.empty()) {
    result.Trailing = pending;
  } else {
    // Lines other than hook errors (output) stay with the last test.
    std::size_t at = 0;
    while (at < pending.size()) {
      std::size_t end = pending.find('\n', at);
      const std::string line = pending.substr(at, end - at + 1);
      at = end + 1;
      if (line.rfind(hook, 0) == 0)
        result.Trailing += line;
      else
        tests.back().second += line;
    }
  }
  return result;
}

/// How a test run in a child process (--isolate, -j) ended.
struct IsolatedResult {
  bool Started = true;  ///< The child process could be created.
  bool Crashed = false; ///< It died of a signal or an exception code.
  std::string Crash;    ///< The signal or exception's name.
  int ExitCode = 0;     ///< Its exit code.
  ChildReport Report;   ///< What it reported.
};

/// The only reporter of an --isolate child: one marker line per test and
/// per hook error, for the parent to read.
class ChildReporter : public reporters::IReporter {
public:
  void onFocussed() override {}
  void onRunStart(uint64_t, bool) override {}
  void onSuiteStart(const utils::Suite &, int) override {}
  void onSuiteEnd(const utils::Suite &, int) override {}
  void onTestPass(const utils::TestCase &,
                  std::chrono::nanoseconds duration) override {
    write("time", std::to_string(duration.count()));
    write("passed");
  }
  void onTestFail(const utils::TestCase &, const std::string &err,
                  std::chrono::nanoseconds duration) override {
    write("time", std::to_string(duration.count()));
    write("failed", err);
  }
  void onTestSkip(const utils::TestCase &) override { write("skipped"); }
  void onBenchmark(const utils::BenchmarkResult &result) override {
    write("bench", utils::encodeBenchmark(result));
  }
  void onHookTimed(const reporters::HookTiming &timing) override {
    write("hooktime", encodeHookTiming(timing));
  }
  void onTestRetried(const utils::TestCase &, int attempts,
                     const std::string &firstFailure) override {
    write("retried", std::to_string(attempts) + " " + firstFailure);
  }
  void onHookError(const utils::Suite &, const std::string &hookName,
                   const std::string &message) override {
    write("hook", hookName + " " + message);
  }
  void onRunEnd(int, int, int) override {}

private:
  static void write(const std::string &status,
                    const std::string &payload = std::string()) {
    std::cout << childMarker(status, payload) << std::flush;
  }
};

} // namespace detail

} // namespace cest

#endif // CEST_CORE_CHILD_PROTOCOL_HPP
