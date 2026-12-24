#ifndef CEST_MACROS_UNIQUE_NAME_HPP
#define CEST_MACROS_UNIQUE_NAME_HPP

/**
 * @file cest/macros/unique_name.hpp
 * @brief Pastes tokens into unique names: CEST_CAT, and what silences Clang's
 * warning on `__COUNTER__`.
 */

/// @brief Pastes two tokens (after expanding CEST_CAT's arguments).
#define CEST_CAT_(a, b) a##b
/// @brief Pastes two tokens, once they are expanded: `CEST_CAT(x_,
/// __COUNTER__)`.
#define CEST_CAT(a, b) CEST_CAT_(a, b)

/// Clang 21+ reports `__COUNTER__` as a C2y extension under -pedantic, which
/// -pedantic-errors turns into an error in the user's test file.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wc2y-extensions")
#define CEST_COUNTER_PUSH_                                                     \
  _Pragma("clang diagnostic push")                                             \
      _Pragma("clang diagnostic ignored \"-Wc2y-extensions\"")
#define CEST_COUNTER_POP_ _Pragma("clang diagnostic pop")
#endif
#endif
#ifndef CEST_COUNTER_PUSH_
#define CEST_COUNTER_PUSH_
#define CEST_COUNTER_POP_
#endif
/// @def CEST_COUNTER_PUSH_
/// @brief Silences Clang's warning on `__COUNTER__`, until CEST_COUNTER_POP_.
/// @def CEST_COUNTER_POP_
/// @brief Ends CEST_COUNTER_PUSH_.

#endif // CEST_MACROS_UNIQUE_NAME_HPP
