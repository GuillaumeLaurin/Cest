#ifndef CEST_UTILS_BENCHMARK_HPP
#define CEST_UTILS_BENCHMARK_HPP

/**
 * @file cest/utils/benchmark.hpp
 * @brief The result of one cest::bench, its statistics and its formatting, for
 * the reporters and the --isolate / -j child protocol.
 */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace cest {

namespace utils {

/// @brief One cest::bench: skipped (without --benchmark), or measured. The
/// times are per iteration, in nanoseconds.
struct BenchmarkResult {
  std::string Name;             ///< The name given to bench().
  std::string TestPath;         ///< The test that ran it.
  bool Skipped = false;         ///< Not measured: --benchmark was not given.
  std::size_t Samples = 0;      ///< Number of timed samples.
  std::uint64_t Iterations = 0; ///< Per sample.
  double MeanNs = 0;            ///< Mean time of one iteration.
  double StdDevNs = 0;          ///< Sample standard deviation.
  double MinNs = 0;             ///< Fastest iteration (of a sample's mean).
  double MedianNs = 0;          ///< Median time of one iteration.
};

/**
 * @brief Fills the statistics of `result`.
 * @param perIteration The time of one iteration in each sample, in ns.
 * @param result Receives Samples, MeanNs, StdDevNs, MinNs and MedianNs.
 */
inline void computeBenchmarkStats(std::vector<double> perIteration,
                                  BenchmarkResult &result) {
  result.Samples = perIteration.size();
  if (perIteration.empty())
    return;
  std::sort(perIteration.begin(), perIteration.end());
  double sum = 0;
  for (const double v : perIteration)
    sum += v;
  const double n = static_cast<double>(perIteration.size());
  result.MeanNs = sum / n;
  double squares = 0;
  for (const double v : perIteration)
    squares += (v - result.MeanNs) * (v - result.MeanNs);
  result.StdDevNs = perIteration.size() > 1 ? std::sqrt(squares / (n - 1)) : 0;
  result.MinNs = perIteration.front();
  const std::size_t mid = perIteration.size() / 2;
  result.MedianNs = perIteration.size() % 2 == 1
                        ? perIteration[mid]
                        : (perIteration[mid - 1] + perIteration[mid]) / 2;
}

/// @brief Formats a duration with one decimal, in ns, µs, ms or s.
/// @param ns The duration in nanoseconds.
/// @return E.g. `412.3 µs`.
inline std::string formatBenchDuration(double ns) {
  const char *unit = "ns";
  double value = ns;
  if (std::abs(ns) >= 1e9) {
    value = ns / 1e9;
    unit = "s";
  } else if (std::abs(ns) >= 1e6) {
    value = ns / 1e6;
    unit = "ms";
  } else if (std::abs(ns) >= 1e3) {
    value = ns / 1e3;
    unit = "\xC2\xB5s";
  }
  char text[64];
  std::snprintf(text, sizeof text, "%.1f %s", value, unit);
  return text;
}

/**
 * @brief The line the reporters print for a benchmark.
 * @param r A measured benchmark.
 * @return E.g. `bench std::sort 10k   mean 412.3 µs   σ 8.1 µs   min
 *         401.0 µs   median 410.2 µs   (100 samples × 12 iterations)`.
 */
inline std::string formatBenchmark(const BenchmarkResult &r) {
  return "bench " + r.Name + "   mean " + formatBenchDuration(r.MeanNs) +
         "   \xCF\x83 " + formatBenchDuration(r.StdDevNs) + "   min " +
         formatBenchDuration(r.MinNs) + "   median " +
         formatBenchDuration(r.MedianNs) + "   (" + std::to_string(r.Samples) +
         " samples \xC3\x97 " + std::to_string(r.Iterations) + " iteration" +
         (r.Iterations == 1 ? "" : "s") + ")";
}

/// @brief Encodes a result for the child protocol.
/// @param r The result.
/// @return One line, its fields separated by '\\x1f'.
inline std::string encodeBenchmark(const BenchmarkResult &r) {
  const auto number = [](double v) {
    char text[40];
    std::snprintf(text, sizeof text, "%.17g", v);
    return std::string(text);
  };
  const char s = '\x1f';
  return r.Name + s + r.TestPath + s + (r.Skipped ? "1" : "0") + s +
         std::to_string(r.Samples) + s + std::to_string(r.Iterations) + s +
         number(r.MeanNs) + s + number(r.StdDevNs) + s + number(r.MinNs) + s +
         number(r.MedianNs);
}

/// @brief Decodes a line of encodeBenchmark().
/// @param line The encoded line.
/// @param r Receives the result.
/// @return False when the line is malformed.
inline bool decodeBenchmark(const std::string &line, BenchmarkResult &r) {
  std::vector<std::string> f;
  std::size_t at = 0;
  for (;;) {
    const std::size_t end = line.find('\x1f', at);
    f.push_back(line.substr(at, end == std::string::npos ? end : end - at));
    if (end == std::string::npos)
      break;
    at = end + 1;
  }
  if (f.size() != 9)
    return false;
  r.Name = f[0];
  r.TestPath = f[1];
  r.Skipped = f[2] == "1";
  r.Samples =
      static_cast<std::size_t>(std::strtoull(f[3].c_str(), nullptr, 10));
  r.Iterations = std::strtoull(f[4].c_str(), nullptr, 10);
  r.MeanNs = std::strtod(f[5].c_str(), nullptr);
  r.StdDevNs = std::strtod(f[6].c_str(), nullptr);
  r.MinNs = std::strtod(f[7].c_str(), nullptr);
  r.MedianNs = std::strtod(f[8].c_str(), nullptr);
  return true;
}

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_BENCHMARK_HPP
