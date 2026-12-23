#ifndef CEST_REPORTERS_TAP_REPORTER_HPP
#define CEST_REPORTERS_TAP_REPORTER_HPP

/**
 * @file cest/reporters/tap_reporter.hpp
 * @brief TapReporter: the run in the Test Anything Protocol (`--reporter=tap`).
 */

#include "cest/reporters/record_reporter.hpp"

#include <ostream>
#include <string>

namespace cest {

namespace reporters {

/**
 * @brief Writes the run in the Test Anything Protocol, version 14.
 *
 * Each test is a test point (`ok 1 - path`). A failure has a YAML block
 * with its message and location; a skipped test is `# SKIP`, an it.todo
 * test `not ok ... # TODO`, and a hook error a failed test point of its
 * own.
 */
class TapReporter : public RecordReporter {
public:
  using RecordReporter::RecordReporter;

  /**
   * @brief Escapes a test point description: `#` would start a directive,
   * so it is escaped, as is `\\`. A newline becomes a space.
   * @param text The test path.
   * @return The description to write after `ok N - `.
   */
  static std::string escapeDescription(const std::string &text) {
    std::string out;
    for (const char c : text) {
      if (c == '#' || c == '\\')
        out += '\\';
      out += c == '\n' ? ' ' : c;
    }
    return out;
  }

protected:
  const char *kind() const override { return "tap"; }

  void write(std::ostream &os, int, int, int) override {
    os << "TAP version 14\n1.." << records().size() << '\n';
    std::size_t n = 0;
    for (const auto &r : records()) {
      ++n;
      const bool ok = r.Kind == Status::Passed || r.Kind == Status::Skipped;
      os << (ok ? "ok " : "not ok ") << n << " - " << escapeDescription(r.Path);
      if (r.Kind == Status::Skipped)
        os << " # SKIP";
      else if (r.Kind == Status::Todo)
        os << " # TODO";
      os << '\n';
      if (ok || r.Kind == Status::Todo)
        continue;

      os << "  ---\n  message: |-\n";
      std::size_t start = 0;
      while (start <= r.Message.size()) {
        std::size_t end = r.Message.find('\n', start);
        if (end == std::string::npos)
          end = r.Message.size();
        os << "    " << r.Message.substr(start, end - start) << '\n';
        start = end + 1;
      }
      os << "  severity: " << (r.Kind == Status::Crashed ? "crashed" : "fail")
         << '\n';
      if (r.Where)
        os << "  at:\n    file: \"" << detail::jsonEscape(r.Where->File)
           << "\"\n    line: " << r.Where->Line << '\n';
      os << "  ...\n";
    }
  }
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_TAP_REPORTER_HPP
