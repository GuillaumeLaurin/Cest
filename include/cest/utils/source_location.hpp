#ifndef CEST_UTILS_SOURCE_LOCATION_HPP
#define CEST_UTILS_SOURCE_LOCATION_HPP
// -*- C++ -*- Header-only

/**
 * @file include/cest/utils/source_location.hpp
 * Where an `expect()` was written, for failure messages.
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

namespace cest {

namespace detail {

#if CEST_HAS_SOURCE_LOCATION
using SourceLocation = std::source_location;
#else
struct SourceLocation {
  static constexpr SourceLocation current() noexcept { return {}; }
  constexpr const char *file_name() const noexcept { return ""; }
  constexpr unsigned line() const noexcept { return 0; }
};
#endif

/// Whether `where` names a place in the source (line 0 means unknown).
inline bool hasLocation(const SourceLocation &where) noexcept {
  return where.line() != 0;
}

} // namespace detail

} // namespace cest

#endif // CEST_UTILS_SOURCE_LOCATION_HPP
