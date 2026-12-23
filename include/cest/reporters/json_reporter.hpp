#ifndef CEST_REPORTERS_JSON_REPORTER_HPP
#define CEST_REPORTERS_JSON_REPORTER_HPP

/**
 * @file cest/reporters/json_reporter.hpp
 * @brief JsonReporter: the run as one JSON document (`--reporter=json`).
 */

#include "cest/reporters/record_reporter.hpp"

#include <chrono>
#include <iomanip>
#include <ostream>
#include <string>

namespace cest {

namespace reporters {

/**
 * @brief Writes the run as one JSON document. The schema (version 1) is
 *        described in the README, "JSON report".
 */
class JsonReporter : public RecordReporter {
public:
  using RecordReporter::RecordReporter;

  /// @brief The name of a status in the report.
  /// @param status How a test ended.
  /// @return "passed", "failed", "skipped", "todo", "crashed" or
  ///         "hookError".
  static const char *statusName(Status status) {
    switch (status) {
    case Status::Passed:
      return "passed";
    case Status::Failed:
      return "failed";
    case Status::Skipped:
      return "skipped";
    case Status::Todo:
      return "todo";
    case Status::Crashed:
      return "crashed";
    case Status::HookError:
      return "hookError";
    }
    return "failed";
  }

protected:
  const char *kind() const override { return "json"; }

  void write(std::ostream &os, int passed, int failed, int skipped) override {
    int todo = 0;
    for (const auto &r : records())
      todo += r.Kind == Status::Todo ? 1 : 0;

    os << "{\n  \"version\": 1,\n  \"success\": "
       << (failed == 0 ? "true" : "false") << ",\n  \"seed\": ";
    if (seed())
      os << *seed();
    else
      os << "null";
    os << ",\n  \"durationMs\": " << milliseconds(elapsed())
       << ",\n  \"totals\": {\"passed\": " << passed
       << ", \"failed\": " << failed << ", \"skipped\": " << skipped
       << ", \"todo\": " << todo
       << ", \"total\": " << (passed + failed + skipped + todo)
       << "},\n  \"tests\": [";

    bool first = true;
    for (const auto &r : records()) {
      if (r.Kind == Status::HookError)
        continue;
      os << (first ? "\n" : ",\n");
      first = false;
      writeEntry(os, r);
    }
    os << (first ? "" : "\n  ") << "],\n  \"hookErrors\": [";
    first = true;
    for (const auto &r : records()) {
      if (r.Kind != Status::HookError)
        continue;
      os << (first ? "\n" : ",\n");
      first = false;
      writeEntry(os, r);
    }
    os << (first ? "" : "\n  ") << "],\n  \"benchmarks\": [";
    first = true;
    for (const auto &b : benchmarks()) {
      os << (first ? "\n" : ",\n");
      first = false;
      writeBenchmark(os, b);
    }
    os << (first ? "" : "\n  ") << "]\n}\n";
  }

private:
  static std::string milliseconds(std::chrono::nanoseconds d) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << std::fixed << std::setprecision(3)
       << std::chrono::duration<double, std::milli>(d).count();
    return os.str();
  }

  static std::string number(double v) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os << std::fixed << std::setprecision(3) << v;
    return os.str();
  }

  static void writeBenchmark(std::ostream &os,
                             const utils::BenchmarkResult &b) {
    os << "    {\"name\": \"" << detail::jsonEscape(b.Name)
       << "\", \"test\": \"" << detail::jsonEscape(b.TestPath)
       << "\", \"skipped\": " << (b.Skipped ? "true" : "false");
    if (!b.Skipped)
      os << ", \"samples\": " << b.Samples
         << ", \"iterations\": " << b.Iterations
         << ", \"meanNs\": " << number(b.MeanNs)
         << ", \"stdDevNs\": " << number(b.StdDevNs)
         << ", \"minNs\": " << number(b.MinNs)
         << ", \"medianNs\": " << number(b.MedianNs);
    os << "}";
  }

  static void writeEntry(std::ostream &os, const Record &r) {
    os << "    {\"path\": \"" << detail::jsonEscape(r.Path)
       << "\", \"file\": \"" << detail::jsonEscape(r.File)
       << "\", \"status\": \"" << statusName(r.Kind)
       << "\", \"durationMs\": " << milliseconds(r.Duration)
       << ", \"attempts\": " << r.Attempts << ", \"message\": ";
    if (r.Kind == Status::Passed || r.Kind == Status::Skipped ||
        r.Kind == Status::Todo)
      os << "null";
    else
      os << '"' << detail::jsonEscape(r.Message) << '"';
    os << ", \"location\": ";
    if (r.Where)
      os << "{\"file\": \"" << detail::jsonEscape(r.Where->File)
         << "\", \"line\": " << r.Where->Line << "}";
    else
      os << "null";
    os << "}";
  }
};

} // namespace reporters

} // namespace cest

#endif // CEST_REPORTERS_JSON_REPORTER_HPP
