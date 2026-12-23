#ifndef CEST_MACROS_COMPILER_DETECT_HPP
#define CEST_MACROS_COMPILER_DETECT_HPP

/**
 * @file cest/macros/compiler_detect.hpp
 * @brief Names the compiler that builds the tests.
 *
 * Defines @ref CEST_COMPILER_STRING, for example `"GCC 13.2.0"` or
 * `"MSVC 2022 (1938)"`, and, under clang-cl, CEST_SIMULATED_STRING: the MSVC
 * version it imitates.
 */

/**
 * @def CEST_COMPILER_STRING
 * @brief The compiler's name and version, as a string literal.
 */

// Clang must be tested before GCC: it defines __GNUC__ too.
#ifdef __clang__
// Apple Clang has other version numbers
#ifdef __apple_build_version__
#define CEST_COMPILER_STRING "Clang " __clang_version__ " (Apple)"
#else
// Clang-cl simulating MSVC
#ifdef _MSC_VER
#define CEST_COMPILER_STRING "Clang-cl " __clang_version__

#if _MSC_VER < 1910
#define CEST_SIMULATED_STRING "MSVC 2015 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 1917
#define CEST_SIMULATED_STRING "MSVC 2017 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 1930
#define CEST_SIMULATED_STRING "MSVC 2019 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 2000
#define CEST_SIMULATED_STRING "MSVC 2022 (" CEST_STRINGIFY(_MSC_VER) ")"
#else
#define CEST_SIMULATED_STRING "MSVC _MSC_VER " CEST_STRINGIFY(_MSC_VER)
#endif
// Normal Clang
#else
#define CEST_COMPILER_STRING "Clang " __clang_version__
#endif
#endif
#elif defined(__GNUC__)
#define CEST_COMPILER_STRING "GCC " __VERSION__
#elif defined(_MSC_VER)
#if _MSC_VER < 1910
#define CEST_COMPILER_STRING "MSVC 2015 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 1917
#define CEST_COMPILER_STRING "MSVC 2017 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 1930
#define CEST_COMPILER_STRING "MSVC 2019 (" CEST_STRINGIFY(_MSC_VER) ")"
#elif _MSC_VER < 2000
#define CEST_COMPILER_STRING "MSVC 2022 (" CEST_STRINGIFY(_MSC_VER) ")"
#else
#define CEST_COMPILER_STRING "MSVC _MSC_VER " CEST_STRINGIFY(_MSC_VER)
#endif
#else
#define CEST_COMPILER_STRING "<unknown compiler>"
#endif

#endif // CEST_MACROS_COMPILER_DETECT_HPP
