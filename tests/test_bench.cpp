// cest::bench, cest::BenchState and cest::doNotOptimize, and the statistics
// and formatting of utils/benchmark.hpp. --benchmark itself, the console
// and JSON output, --isolate and -j are checked by test_bench_fixture.cpp
// (the "bench_" tests).
#include "cest/core.hpp"

#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

/// Benchmarks on, with `samples` samples, for one scope.
struct BenchmarksOn {
  explicit BenchmarksOn(int samples) {
    cest::Runner::instance().setBenchmarks(true, samples);
  }
  ~BenchmarksOn() { cest::Runner::instance().setBenchmarks(false); }
  BenchmarksOn(const BenchmarksOn &) = delete;
  BenchmarksOn &operator=(const BenchmarksOn &) = delete;
};

std::uint64_t sumTo(std::uint64_t n) {
  std::uint64_t total = 0;
  for (std::uint64_t i = 0; i < n; ++i) {
    total += i;
    cest::doNotOptimize(total);
  }
  return total;
}

} // namespace

TEST_SUITE("bench") {
  cest::describe("statistics", []() {
    cest::it("computes mean, deviation, min and median", []() {
      cest::utils::BenchmarkResult r;
      cest::utils::computeBenchmarkStats({4, 1, 3, 2}, r);
      cest::expect(r.Samples).toBe(size_t(4));
      cest::expect(r.MeanNs).toBeWithinAbsolute(2.5, 1e-12);
      cest::expect(r.StdDevNs).toBeWithinAbsolute(1.2909944487358056, 1e-12);
      cest::expect(r.MinNs).toBeWithinAbsolute(1.0, 0.0);
      cest::expect(r.MedianNs).toBeWithinAbsolute(2.5, 0.0);
      cest::utils::computeBenchmarkStats({5, 9, 7}, r);
      cest::expect(r.MedianNs).toBeWithinAbsolute(7.0, 0.0);
      cest::utils::computeBenchmarkStats({3}, r);
      cest::expect(r.StdDevNs).toBeWithinAbsolute(0.0, 0.0);
      cest::utils::computeBenchmarkStats({}, r);
      cest::expect(r.Samples).toBe(size_t(0));
    });

    cest::it("formats durations in the right unit", []() {
      using cest::utils::formatBenchDuration;
      cest::expect(formatBenchDuration(12.34)).toBe(std::string("12.3 ns"));
      cest::expect(formatBenchDuration(1500))
          .toBe(std::string("1.5 \xC2\xB5s"));
      cest::expect(formatBenchDuration(2e6)).toBe(std::string("2.0 ms"));
      cest::expect(formatBenchDuration(3e9)).toBe(std::string("3.0 s"));
    });

    cest::it("formats a result on one line", []() {
      cest::utils::BenchmarkResult r;
      r.Name = "sort";
      r.Samples = 100;
      r.Iterations = 12;
      r.MeanNs = 412300;
      r.StdDevNs = 8100;
      r.MinNs = 401000;
      r.MedianNs = 410200;
      cest::expect(cest::utils::formatBenchmark(r))
          .toBe(
              std::string("bench sort   mean 412.3 \xC2\xB5s   \xCF\x83 8.1 "
                          "\xC2\xB5s   min 401.0 \xC2\xB5s   median 410.2 "
                          "\xC2\xB5s   (100 samples \xC3\x97 12 iterations)"));
    });

    cest::it("round-trips through the child protocol", []() {
      cest::utils::BenchmarkResult r;
      r.Name = "a name";
      r.TestPath = "suite.test";
      r.Samples = 7;
      r.Iterations = 3;
      r.MeanNs = 1.25;
      r.StdDevNs = 0.5;
      r.MinNs = 1;
      r.MedianNs = 1.125;
      cest::utils::BenchmarkResult back;
      cest::expect(
          cest::utils::decodeBenchmark(cest::utils::encodeBenchmark(r), back))
          .toBe(true);
      cest::expect(back.Name + "|" + back.TestPath)
          .toBe(std::string("a name|suite.test"));
      cest::expect(back.Samples).toBe(size_t(7));
      cest::expect(back.Iterations).toBe(std::uint64_t(3));
      cest::expect(back.MedianNs).toBeWithinAbsolute(1.125, 0.0);
      cest::expect(back.Skipped).toBe(false);
      cest::expect(cest::utils::decodeBenchmark("not\x1f"
                                                "enough",
                                                back))
          .toBe(false);
    });
  });

  cest::describe("cest::bench", []() {
    cest::it("does not run without --benchmark", []() {
      bool ran = false;
      const auto r =
          cest::bench("skipped", [&ran](cest::BenchState &) { ran = true; });
      cest::expect(ran).toBe(false);
      cest::expect(r.Skipped).toBe(true);
      cest::expect(r.TestPath)
          .toBe(std::string("cest::bench.does not run without --benchmark"));
    });

    cest::it("gives consistent statistics on a fixed workload", []() {
      BenchmarksOn on(20);
      const auto r = cest::bench("sum 1000", [](cest::BenchState &state) {
        state.measure([] { return sumTo(1000); });
      });
      cest::expect(r.Skipped).toBe(false);
      cest::expect(r.Samples).toBe(size_t(20));
      cest::expect(r.Iterations).toBeGreaterThanOrEqual(std::uint64_t(1));
      cest::expect(r.MeanNs).toBeGreaterThan(0.0);
      cest::expect(r.MinNs).toBeLessThanOrEqual(r.MedianNs);
      cest::expect(r.MinNs).toBeLessThanOrEqual(r.MeanNs);
      cest::expect(r.StdDevNs).toBeGreaterThanOrEqual(0.0);
      cest::expect(r.MinNs).toBeGreaterThan(0.0);
      // No bound on the deviation: on a loaded machine (CI, -j) one slow
      // sample can make it larger than the mean.
    });

    cest::it("measures more for more work: doNotOptimize keeps it", []() {
      BenchmarksOn on(10);
      const auto empty = cest::bench(
          "empty", [](cest::BenchState &state) { state.measure([] {}); });
      const auto work = cest::bench("sum", [](cest::BenchState &state) {
        state.measure([] { sumTo(10000); });
      });
      cest::expect(work.MeanNs).toBeGreaterThan(empty.MeanNs * 10);
    });

    cest::it("keeps the setup outside the measurement", []() {
      BenchmarksOn on(5);
      const auto r = cest::bench("setup", [](cest::BenchState &state) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        state.measure([] {});
      });
      // The 2 ms sleep runs once per sample, the empty body many times.
      cest::expect(r.MeanNs).toBeLessThan(1e6);
      cest::expect(r.Iterations).toBeGreaterThan(std::uint64_t(1));
    });

    cest::it("adapts the iterations to the work", []() {
      BenchmarksOn on(5);
      const auto slow = cest::bench("slow", [](cest::BenchState &state) {
        state.measure(
            [] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); });
      });
      cest::expect(slow.Iterations).toBe(std::uint64_t(1));
      cest::expect(slow.MinNs).toBeGreaterThanOrEqual(2e6);
    });

    cest::it("requires one call of measure", []() {
      BenchmarksOn on(5);
      cest::expect(
          cest::Void([] { cest::bench("none", [](cest::BenchState &) {}); }))
          .toThrowMessage("cest::bench: the benchmark function must call "
                          "state.measure(...)");
      cest::expect(cest::Void([] {
        cest::bench("twice", [](cest::BenchState &state) {
          state.measure([] {});
          state.measure([] {});
        });
      })).toThrowType<std::logic_error>();
    });

    cest::it("tells the work its iterations", []() {
      BenchmarksOn on(3);
      std::uint64_t seen = 0;
      cest::bench("iterations", [&seen](cest::BenchState &state) {
        seen = state.iterations();
        state.measure([] {});
      });
      cest::expect(seen).toBeGreaterThanOrEqual(std::uint64_t(1));
    });
  });
}
