#ifndef CEST_UTILS_COLORS_HPP
#define CEST_UTILS_COLORS_HPP

/**
 * @file cest/utils/colors.hpp
 * @brief ANSI escape codes for the console output, off when NO_COLOR is set.
 *
 * Each function returns its escape code, or an empty string when colors are
 * disabled, so they can be streamed unconditionally:
 * `std::cout << red() << "failed" << reset();`.
 */

#include <cstdlib>

namespace cest {

/**
 * @namespace cest::utils
 * @brief Building blocks of the runner: test tree, ordering, processes,
 * snapshots, colors.
 */
namespace utils {

/**
 * @brief Whether the output may use colors.
 * @return False when the NO_COLOR environment variable is set (to any
 * value). Read once, at the first call.
 */
inline bool colorEnabled() {
  static const bool v = []() {
#if defined(_WIN32) || defined(_WIN64)
    char *val = nullptr;
    size_t len = 0;
    bool no_color = (_dupenv_s(&val, &len, "NO_COLOR") == 0 && val != nullptr);
    free(val);
    return !no_color;
#else
    return std::getenv("NO_COLOR") == nullptr;
#endif // defined(_WIN32) || defined(_WIN64)
  }();
  return v;
}

/// @name Foreground colors
/// @{

/// @brief Red text. @return The escape code, or "" without colors.
inline const char *red() { return colorEnabled() ? "\033[31m" : ""; }
/// @brief Green text. @return The escape code, or "" without colors.
inline const char *green() { return colorEnabled() ? "\033[32m" : ""; }
/// @brief Yellow text. @return The escape code, or "" without colors.
inline const char *yellow() { return colorEnabled() ? "\033[33m" : ""; }
/// @brief Magenta text. @return The escape code, or "" without colors.
inline const char *magenta() { return colorEnabled() ? "\033[35m" : ""; }
/// @brief Gray text. @return The escape code, or "" without colors.
inline const char *gray() { return colorEnabled() ? "\033[90m" : ""; }
/// @brief Black text. @return The escape code, or "" without colors.
inline const char *black() { return colorEnabled() ? "\033[30m" : ""; }
/// @brief White text. @return The escape code, or "" without colors.
inline const char *white() { return colorEnabled() ? "\033[37m" : ""; }
/// @}

/// @name Background colors
/// @{

/// @brief Green background. @return The escape code, or "" without colors.
inline const char *bgGreen() { return colorEnabled() ? "\033[42m" : ""; }
/// @brief Red background. @return The escape code, or "" without colors.
inline const char *bgRed() { return colorEnabled() ? "\033[41m" : ""; }
/// @brief Yellow background. @return The escape code, or "" without colors.
inline const char *bgYellow() { return colorEnabled() ? "\033[43m" : ""; }
/// @}

/// @name Modifiers
/// @{

/// @brief Bold text. @return The escape code, or "" without colors.
inline const char *bold() { return colorEnabled() ? "\033[1m" : ""; }
/// @brief Dim text. @return The escape code, or "" without colors.
inline const char *dim() { return colorEnabled() ? "\033[2m" : ""; }
/// @brief Italic text. @return The escape code, or "" without colors.
inline const char *italic() { return colorEnabled() ? "\033[3m" : ""; }
/// @brief Ends every color and modifier. @return The escape code, or "".
inline const char *reset() { return colorEnabled() ? "\033[0m" : ""; }
/// @}

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_COLORS_HPP