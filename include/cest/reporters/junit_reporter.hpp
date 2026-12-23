#ifndef CEST_REPORTERS_JUNIT_REPORTER_HPP
#define CEST_REPORTERS_JUNIT_REPORTER_HPP

/**
 * @file cest/reporters/junit_reporter.hpp
 * @brief JUnitReporter: the run as JUnit XML (`--reporter=junit`).
 */

#include "cest/reporters/i_reporter.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace cest {

namespace reporters {

/**
 * @brief Writes the run as a JUnit XML report.
 *
 * One `<testsuite>` is emitted per TEST_SUITE file. Nested describe blocks
 * are flattened into dotted names ("outer.inner.test name"). The file path is
 * the testsuite name and the testcase `file` attribute; the file name without
 * its extension ("test_core") is the testcase classname. Failing tests
 * become `<failure>`, hook errors become `<error>`, skipped tests become
 * `<skipped/>`.
 *
 * The report is written once, in onRunEnd.
 */
class JUnitReporter : public IReporter {
public:
  /// @brief Writes the report to a file. Missing parent directories are
  /// created.
  /// @param path The report file.
  explicit JUnitReporter(std::string path) : Path(std::move(path)) {}

  /// @brief Writes the report to an existing stream (used by tests).
  /// @param stream The stream; it must outlive the reporter.
  explicit JUnitReporter(std::ostream &stream) : Out(&stream) {}

  ~JUnitReporter() override = default;

  /**
   * @brief Escapes a string for use in XML attribute values and text nodes.
   * Characters that are illegal in XML 1.0 (most control characters) are
   * replaced with '?'.
   * @param text Any text.
   * @return It escaped.
   */
  static std::string escape(const std::string &text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
      const auto c = static_cast<unsigned char>(ch);
      switch (ch) {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      case '\'':
        out += "&apos;";
        break;
      case '\n':
        out += "&#10;";
        break;
      case '\r':
        out += "&#13;";
        break;
      case '\t':
        out += "&#9;";
        break;
      default:
        out += (c < 0x20 || c == 0x7F) ? '?' : ch;
        break;
      }
    }
    return out;
  }

  void onFocussed() override {}

  void onRunStart(uint64_t /*seed*/, bool /*passed*/) override {
    Files.clear();
    Names.clear();
    Current = nullptr;
    StartTime = std::chrono::system_clock::now();
  }

  void onSuiteStart(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      Files.emplace_back();
      Files.back().Name = suite.File;
      Files.back().ClassName = classNameOf(suite.File);
      Current = &Files.back();
      Names.clear();
      return;
    }
    Names.push_back(suite.Name);
  }

  void onSuiteEnd(const utils::Suite &suite, int /*depth*/) override {
    if (suite.IsTestSuiteRoot) {
      Names.clear();
      Current = nullptr;
      return;
    }
    if (!Names.empty())
      Names.pop_back();
  }

  void onTestRetried(const utils::TestCase &, int attempts,
                     const std::string &firstFailure) override {
    PendingNote = "flaky: passed on attempt " + std::to_string(attempts) +
                  "\nfirst failure:\n" + firstFailure;
  }

  void onTestPass(const utils::TestCase &test,
                  std::chrono::nanoseconds duration) override {
    Case &c = addCase(fullName(test.Name), duration);
    c.Kind = CaseKind::Pass;
    c.Note = std::move(PendingNote);
    PendingNote.clear();
  }

  void onTestFail(const utils::TestCase &test, const std::string &err,
                  std::chrono::nanoseconds duration) override {
    Case &c = addCase(fullName(test.Name), duration);
    c.Kind = CaseKind::Failure;
    c.Message = err;
  }

  /// A crash is an `<error>`, not a `<failure>`: the test did not get to
  /// check anything.
  void onTestCrash(const utils::TestCase &test, const std::string &crash,
                   std::chrono::nanoseconds duration) override {
    Case &c = addCase(fullName(test.Name), duration);
    c.Kind = CaseKind::Error;
    c.ErrorType = "Crash";
    c.Message = "crashed: " + crash;
  }

  void onTestSkip(const utils::TestCase &test) override {
    Case &c = addCase(fullName(test.Name), std::chrono::nanoseconds{0});
    c.Kind = CaseKind::Skipped;
  }

  void onTestTodo(const utils::TestCase &test) override {
    Case &c = addCase(fullName(test.Name), std::chrono::nanoseconds{0});
    c.Kind = CaseKind::Skipped;
    c.Message = "todo";
  }

  void onHookError(const utils::Suite & /*suite*/, const std::string &hookName,
                   const std::string &message) override {
    Case &c = addCase(fullName(hookName), std::chrono::nanoseconds{0});
    c.Kind = CaseKind::Error;
    c.Message = hookName + " threw: " + message;
  }

  void onRunEnd(int /*passed*/, int /*failed*/, int /*skipped*/) override {
    std::ostringstream xml;
    xml.imbue(std::locale::classic());
    write(xml);

    if (Out != nullptr) {
      *Out << xml.str();
      Out->flush();
      return;
    }

    std::error_code ec;
    const std::filesystem::path target(Path);
    if (target.has_parent_path())
      std::filesystem::create_directories(target.parent_path(), ec);

    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    if (!file) {
      std::cerr << "cest: cannot open '" << Path
                << "' for writing the JUnit report\n";
      return;
    }
    file << xml.str();
  }

private:
  enum class CaseKind { Pass, Failure, Error, Skipped };

  struct Case {
    std::string Name;
    std::chrono::nanoseconds Duration{0};
    CaseKind Kind = CaseKind::Pass;
    std::string Message;
    std::string ErrorType = "HookError"; ///< `type` of an `<error>`.
    std::string Note; ///< `<system-out>` of a pass, e.g. a flaky test.
  };

  struct FileRecord {
    std::string Name;      ///< File path; empty for tests outside a TEST_SUITE.
    std::string ClassName; ///< File name without its extension.
    std::vector<Case> Cases;
  };

  std::string Path;
  std::string PendingNote; ///< From onTestRetried, for the next pass.
  std::ostream *Out = nullptr;
  std::vector<FileRecord> Files;
  FileRecord *Current = nullptr;
  std::vector<std::string> Names;
  std::chrono::system_clock::time_point StartTime;

  std::string fullName(const std::string &leaf) const {
    std::string name;
    for (const auto &n : Names) {
      if (n.empty())
        continue;
      name += n;
      name += '.';
    }
    return name + leaf;
  }

  Case &addCase(std::string name, std::chrono::nanoseconds duration) {
    if (Current == nullptr) {
      Files.emplace_back();
      Current = &Files.back();
    }
    Current->Cases.emplace_back();
    Case &c = Current->Cases.back();
    c.Name = std::move(name);
    c.Duration = duration;
    return c;
  }

  /// "tests/test_core.cpp" -> "test_core". Falls back to the whole string
  /// when it has no stem, and to "cest" when it is empty.
  static std::string classNameOf(const std::string &file) {
    if (file.empty())
      return "cest";
    const auto slash = file.find_last_of("/\\");
    std::string base =
        slash == std::string::npos ? file : file.substr(slash + 1);
    const auto dot = base.find_last_of('.');
    if (dot != std::string::npos && dot != 0)
      base.erase(dot);
    return base.empty() ? file : base;
  }

  static std::string seconds(std::chrono::nanoseconds d) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os.setf(std::ios::fixed);
    os.precision(3);
    os << std::chrono::duration<double>(d).count();
    return os.str();
  }

  static std::string timestamp(std::chrono::system_clock::time_point tp) {
    const std::time_t t = std::chrono::system_clock::to_time_t(tp);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &utc);
    return buf;
  }

  struct Counts {
    int Tests = 0;
    int Failures = 0;
    int Errors = 0;
    int Skipped = 0;
    std::chrono::nanoseconds Time{0};
  };

  static Counts count(const std::vector<Case> &cases) {
    Counts c;
    for (const auto &k : cases) {
      ++c.Tests;
      c.Time += k.Duration;
      if (k.Kind == CaseKind::Failure)
        ++c.Failures;
      else if (k.Kind == CaseKind::Error)
        ++c.Errors;
      else if (k.Kind == CaseKind::Skipped)
        ++c.Skipped;
    }
    return c;
  }

  static std::string firstLine(const std::string &text) {
    const auto pos = text.find('\n');
    return pos == std::string::npos ? text : text.substr(0, pos);
  }

  void write(std::ostream &os) const {
    Counts total;
    for (const auto &f : Files) {
      const Counts c = count(f.Cases);
      total.Tests += c.Tests;
      total.Failures += c.Failures;
      total.Errors += c.Errors;
      total.Skipped += c.Skipped;
      total.Time += c.Time;
    }

    os << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    os << "<testsuites name=\"cest\" tests=\"" << total.Tests
       << "\" failures=\"" << total.Failures << "\" errors=\"" << total.Errors
       << "\" skipped=\"" << total.Skipped << "\" time=\""
       << seconds(total.Time) << "\">\n";

    for (const auto &f : Files) {
      const Counts c = count(f.Cases);
      const std::string suiteName = f.Name.empty() ? "cest" : f.Name;
      const std::string className = f.ClassName.empty() ? "cest" : f.ClassName;
      os << "  <testsuite name=\"" << escape(suiteName) << "\" tests=\""
         << c.Tests << "\" failures=\"" << c.Failures << "\" errors=\""
         << c.Errors << "\" skipped=\"" << c.Skipped << "\" time=\""
         << seconds(c.Time) << "\" timestamp=\"" << timestamp(StartTime)
         << "\">\n";

      for (const auto &k : f.Cases) {
        os << "    <testcase classname=\"" << escape(className) << "\" name=\""
           << escape(k.Name) << "\"";
        if (!f.Name.empty())
          os << " file=\"" << escape(f.Name) << "\"";
        os << " time=\"" << seconds(k.Duration) << "\"";

        switch (k.Kind) {
        case CaseKind::Pass:
          if (k.Note.empty())
            os << "/>\n";
          else
            os << ">\n      <system-out>" << escape(k.Note)
               << "</system-out>\n    </testcase>\n";
          break;
        case CaseKind::Skipped:
          if (k.Message.empty())
            os << ">\n      <skipped/>\n    </testcase>\n";
          else
            os << ">\n      <skipped message=\"" << escape(k.Message)
               << "\"/>\n    </testcase>\n";
          break;
        case CaseKind::Failure:
          os << ">\n      <failure message=\"" << escape(firstLine(k.Message))
             << "\" type=\"AssertionError\">" << escape(k.Message)
             << "</failure>\n    </testcase>\n";
          break;
        case CaseKind::Error:
          os << ">\n      <error message=\"" << escape(firstLine(k.Message))
             << "\" type=\"" << k.ErrorType << "\">" << escape(k.Message)
             << "</error>\n    </testcase>\n";
          break;
        }
      }
      os << "  </testsuite>\n";
    }

    os << "</testsuites>\n";
  }
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_JUNIT_REPORTER_HPP
