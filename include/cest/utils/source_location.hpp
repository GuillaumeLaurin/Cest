#ifndef CEST_UTILS_SOURCE_LOCATION_HPP
#define CEST_UTILS_SOURCE_LOCATION_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/utils/source_location.hpp
 * @brief Where an `expect()` was written, for failure messages.
 *
 * `std::source_location` when the standard library has it. Otherwise (older
 * libc++), a stand-in that knows no location: failures are then reported
 * without `at <file>:<line>`.
 */

#include <version>

#if defined(__cpp_lib_source_location) && __cpp_lib_source_location >= 201907L
#include <source_location>
#define CEST_HAS_SOURCE_LOCATION 1
#else
#define CEST_HAS_SOURCE_LOCATION 0
#endif

/// @def CEST_HAS_SOURCE_LOCATION
/// @brief 1 when `<source_location>` is available, else 0.

namespace cest {

namespace detail {

#if CEST_HAS_SOURCE_LOCATION
/// @brief The place in the source a call was written: std::source_location.
using SourceLocation = std::source_location;
#else
/// @brief Stand-in for std::source_location that knows no location.
struct SourceLocation {
  /// @brief An unknown location.
  /// @return A location with no file and line 0.
  static constexpr SourceLocation current() noexcept { return {}; }
  /// @brief The file name.
  /// @return Always an empty string.
  constexpr const char *file_name() const noexcept { return ""; }
  /// @brief The line.
  /// @return Always 0, which means unknown.
  constexpr unsigned line() const noexcept { return 0; }
};
#endif

/**
 * @brief Whether `where` names a place in the source.
 * @param where The location to check.
 * @return False for line 0, which means unknown.
 */
inline bool hasLocation(const SourceLocation &where) noexcept {
  return where.line() != 0;
}

} // namespace detail

} // namespace cest

#endif // CEST_UTILS_SOURCE_LOCATION_HPP
