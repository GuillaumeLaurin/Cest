#ifndef CEST_UTILS_COVERAGE_FLUSH_HPP
#define CEST_UTILS_COVERAGE_FLUSH_HPP

/**
 * @file cest/utils/coverage_flush.hpp
 * @brief Writes the coverage counters before an abrupt exit.
 *
 * In a coverage build, write the coverage counters before the process ends
 * with std::_Exit or TerminateProcess, which skip the writer that gcov and
 * the LLVM profile runtime register with atexit: without it, a crashing,
 * timed-out or death-test child would count nothing. cest_enable_coverage_
 * flags() (cmake/Modules/CestCoverage.cmake) defines CEST_COVERAGE_GCOV or
 * CEST_COVERAGE_LLVM; any other build compiles this to nothing.
 */

#if defined(CEST_COVERAGE_GCOV)
extern "C" void __gcov_dump(void);
#elif defined(CEST_COVERAGE_LLVM)
extern "C" int __llvm_profile_write_file(void);
#endif

namespace cest::detail {

/// @brief Writes the coverage counters now, in a coverage build; does
/// nothing in any other build.
inline void flushCoverage() noexcept {
#if defined(CEST_COVERAGE_GCOV)
  __gcov_dump();
#elif defined(CEST_COVERAGE_LLVM)
  (void)__llvm_profile_write_file();
#endif
}

} // namespace cest::detail

#endif // CEST_UTILS_COVERAGE_FLUSH_HPP
