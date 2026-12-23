#ifndef CEST_MACROS_STRINGIFY_HPP
#define CEST_MACROS_STRINGIFY_HPP

/**
 * @file cest/macros/stringify.hpp
 * @brief Turns a macro argument into a string literal.
 */

#ifndef CEST_STRINGIFY
/// @brief Stringizes `x` as written. Use CEST_STRINGIFY instead.
#define CEST_STRINGIFY_(x) #x
/**
 * @def CEST_STRINGIFY
 * @brief Stringizes `x` after expanding it: `CEST_STRINGIFY(__LINE__)` gives
 * `"42"`, not `"__LINE__"`.
 */
#define CEST_STRINGIFY(x) CEST_STRINGIFY_(x)
#endif // CEST_STRINGIFY

#endif // CEST_MACROS_STRINGIFY_HPP
