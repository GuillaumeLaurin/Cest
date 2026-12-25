#ifndef CEST_CORE_LEAK_WINDOW_HPP
#define CEST_CORE_LEAK_WINDOW_HPP

/**
 * @file cest/core/leak_window.hpp
 * @brief The allocation counters of CEST_LEAK_DETECTION, and the window (one
 * test) they count. The operator new that feeds them is in
 * cest/utils/leak_detection.hpp.
 */

#include <atomic>
#include <cstdint>
#include <string>

namespace cest {

namespace detail {

/// @brief Allocation counters of CEST_LEAK_DETECTION. Constant-initialised and
/// trivially destructible, so the replaced operator new can use them at
/// any time, also before main and after exit.
struct LeakCounters {
  std::atomic<bool> Installed{false};      ///< CEST_LEAK_DETECTION is on.
  std::atomic<bool> UnderSanitizer{false}; ///< ... but turned off.
  /// The window that counts, 0 when none; allocations remember theirs.
  std::atomic<std::uint64_t> Window{0};
  std::atomic<std::uint64_t> LastWindow{0}; ///< The last window started.
  std::atomic<long long> Count{0};          ///< Live allocations of the window.
  std::atomic<long long> Bytes{0};          ///< Their size, in bytes.
};

/// @brief The counters of the program.
inline LeakCounters GLeakCounters;

/// @brief What a test left allocated.
struct LeakReport {
  long long Count = 0; ///< Live allocations.
  long long Bytes = 0; ///< Their size, in bytes.
};

/// @brief Count the allocations from now on (see CEST_LEAK_DETECTION).
inline void beginLeakWindow() {
  auto &c = GLeakCounters;
  c.Count.store(0, std::memory_order_relaxed);
  c.Bytes.store(0, std::memory_order_relaxed);
  c.Window.store(c.LastWindow.fetch_add(1) + 1, std::memory_order_release);
}

/// @brief Stops counting.
/// @return The allocations of the window still alive.
inline LeakReport endLeakWindow() {
  auto &c = GLeakCounters;
  LeakReport report{c.Count.load(std::memory_order_acquire),
                    c.Bytes.load(std::memory_order_acquire)};
  c.Window.store(0, std::memory_order_release);
  return report;
}

/// @brief The failure message of a leak.
/// @param leaks What the test left allocated.
/// @return E.g. "leaked 2 allocations, 96 bytes, during the test".
inline std::string describeLeaks(const LeakReport &leaks) {
  return "leaked " + std::to_string(leaks.Count) + " allocation" +
         (leaks.Count == 1 ? "" : "s") + ", " + std::to_string(leaks.Bytes) +
         " byte" + (leaks.Bytes == 1 ? "" : "s") + ", during the test";
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_LEAK_WINDOW_HPP
