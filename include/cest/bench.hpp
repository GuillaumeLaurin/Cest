#ifndef CEST_BENCH_HPP
#define CEST_BENCH_HPP

/**
 * @file cest/bench.hpp
 * @brief Micro-benchmarks inside tests: cest::bench(name, fn) measures the part
 * of fn passed to state.measure(), with a warm-up, adaptive iterations and
 * statistics, when the run has --benchmark. Included by core.hpp.
 */
#include "cest/core/runner.hpp"
#include "cest/utils/benchmark.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
#include <atomic>
#endif

namespace cest {

/**
 * @brief Make the compiler believe `value` is used, so that the work that
 *        computes it is not optimised away.
 * @param value The result to keep.
 */
template <typename T> inline void doNotOptimize(const T &value) {
#if defined(__GNUC__) || defined(__clang__)
  asm volatile("" : : "r,m"(value) : "memory");
#else
  static const void *volatile Sink;
  Sink = &value;
  std::atomic_signal_fence(std::memory_order_seq_cst);
#endif
}

/// @brief Given to a cest::bench function: pass the part to measure to
/// measure().
class BenchState {
public:
  /**
   * @brief Runs `work` as many times as the sample needs, timed. Call it
   * once per call of the benchmark function; the code around it is setup.
   * @param work The code to measure. A result it returns is kept alive with
   *        doNotOptimize().
   * @throws std::logic_error When called twice in one call.
   */
  template <typename Work> void measure(Work &&work) {
    if (Measured)
      throw std::logic_error(
          "cest::bench: state.measure() was called twice in one call of the "
          "benchmark function");
    Measured = true;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint64_t i = 0; i < Iterations; ++i) {
      if constexpr (std::is_void_v<std::invoke_result_t<Work &>>) {
        work();
      } else {
        doNotOptimize(work());
      }
    }
    Elapsed = std::chrono::steady_clock::now() - start;
  }

  /// @brief Times the measured part runs in this sample.
  /// @return The iteration count.
  std::uint64_t iterations() const { return Iterations; }

private:
  template <typename Fn>
  friend utils::BenchmarkResult bench(const std::string &, Fn &&);

  std::uint64_t Iterations = 1;
  bool Measured = false;
  std::chrono::nanoseconds Elapsed{0};
};

namespace detail {

/// @brief The shortest sample, in ns: iterations grow until one lasts this.
inline constexpr long long BenchMinSampleNs = 1'000'000;
/// @brief The warm-up before the samples, in ns.
inline constexpr long long BenchWarmUpNs = 10'000'000;

} // namespace detail

/**
 * @brief Measure the part of `fn` given to `state.measure()`. Without
 *        --benchmark it is not run, only listed as skipped. Returns the
 *        result (times per iteration, in nanoseconds), also reported.
 *
 * @code
 * cest::bench("std::sort 10k", [&](cest::BenchState &state) {
 *   auto copy = data;                       // setup, not measured
 *   state.measure([&] { std::sort(copy.begin(), copy.end()); });
 * });
 * @endcode
 *
 * @param name The benchmark's name in the reports.
 * @param fn Called with a BenchState once per sample; it must call
 *        BenchState::measure() once.
 * @return The result, also given to the reporters.
 * @throws std::logic_error When `fn` does not call measure().
 */
template <typename Fn>
utils::BenchmarkResult bench(const std::string &name, Fn &&fn) {
  Runner &runner = Runner::instance();
  utils::BenchmarkResult result;
  result.Name = name;
  result.TestPath = runner.currentTestPath();
  if (!runner.benchmarksEnabled()) {
    result.Skipped = true;
    runner.reportBenchmark(result);
    return result;
  }

  BenchState state;
  const auto sample = [&](std::uint64_t iterations) {
    state.Iterations = iterations;
    state.Measured = false;
    state.Elapsed = std::chrono::nanoseconds(0);
    fn(state);
    if (!state.Measured)
      throw std::logic_error("cest::bench: the benchmark function must call "
                             "state.measure(...)");
    return state.Elapsed;
  };

  // Calibration: grow the iterations until a sample lasts 1 ms (or the
  // optimiser removed the work, and no count is enough), then warm up for
  // 10 ms in all. The warm-up counts the wall time of the whole calls,
  // setup included: a measured part that takes no time still ends it.
  const auto warmStart = std::chrono::steady_clock::now();
  const auto warmedFor = [&warmStart] {
    return (std::chrono::steady_clock::now() - warmStart).count();
  };
  std::uint64_t iterations = 1;
  for (;;) {
    const auto elapsed = sample(iterations);
    if (elapsed.count() >= detail::BenchMinSampleNs ||
        iterations >= (1ULL << 40))
      break;
    iterations *= elapsed.count() * 10 < detail::BenchMinSampleNs ? 10 : 2;
  }
  while (warmedFor() < detail::BenchWarmUpNs)
    sample(iterations);

  std::vector<double> perIteration;
  const int samples = runner.benchmarkSamples();
  perIteration.reserve(static_cast<std::size_t>(samples));
  for (int i = 0; i < samples; ++i)
    perIteration.push_back(static_cast<double>(sample(iterations).count()) /
                           static_cast<double>(iterations));
  result.Iterations = iterations;
  utils::computeBenchmarkStats(std::move(perIteration), result);
  runner.reportBenchmark(result);
  return result;
}

} // namespace cest

#endif // CEST_BENCH_HPP
