#ifndef CEST_MACROS_ATTRIBUTES_HPP
#define CEST_MACROS_ATTRIBUTES_HPP

/**
 * @file cest/macros/attributes.hpp
 * @brief Attributes that keep a function out of line, for hot-patching.
 */

/**
 * @def CEST_NOINLINE_ATTR
 * @brief The compiler's "never inline" attribute, or nothing if it has none.
 */
#if defined(_MSC_VER) && !defined(__clang__)
#define CEST_NOINLINE_ATTR __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define CEST_NOINLINE_ATTR __attribute__((noinline))
#else
#define CEST_NOINLINE_ATTR
#endif

/**
 * @def CEST_NOIPA_ATTR
 * @brief GCC's `noipa`: no inter-procedural optimization of the function, so
 * callers cannot see through it. Empty with other compilers.
 */
#if defined(__GNUC__) && !defined(__clang__) && !defined(__INTEL_COMPILER)
#define CEST_NOIPA_ATTR __attribute__((noipa))
#else
#define CEST_NOIPA_ATTR
#endif

/**
 * @def CEST_NOINLINE
 * @brief Keeps a function out of line and opaque to the optimizer.
 */
#define CEST_NOINLINE CEST_NOINLINE_ATTR CEST_NOIPA_ATTR

/**
 * @def CEST_MOCKABLE
 * @brief Marks a function as a candidate for cest::hotpatch().
 *
 * When linking against Cest::Mock, this annotation is optional: the build
 * disables inlining globally. When linking against Cest::MockStrict, this
 * annotation is required on any function you intend to hotpatch.
 */
#define CEST_MOCKABLE CEST_NOINLINE

#endif // CEST_MACROS_ATTRIBUTES_HPP