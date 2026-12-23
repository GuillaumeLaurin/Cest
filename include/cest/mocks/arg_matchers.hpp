#ifndef CEST_MOCKS_ARG_MATCHERS_HPP
#define CEST_MOCKS_ARG_MATCHERS_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/mocks/arg_matchers.hpp
 * @brief Argument matchers for the call assertions of mocks:
 *
 * @code
 * expect(send).toHaveBeenCalledWith(
 *     cest::any<std::string>(),
 *     cest::that<int>([](int n) { return n > 0; }, "positive"));
 * expect(log).toHaveBeenCalledWith(cest::anything(), 42);
 * @endcode
 *
 * Each one stands for one argument. Literal arguments keep comparing with
 * `==`.
 */

#include "cest/utils/type_name.hpp"

#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cest {

namespace detail {

/// @brief Base of every argument matcher, so call assertions can tell them from
/// literal arguments.
struct ArgMatcherBase {};

/// @brief Whether `T` is an argument matcher rather than a literal value.
template <typename T>
inline constexpr bool IsArgMatcher =
    std::is_base_of_v<ArgMatcherBase, std::decay_t<T>>;

} // namespace detail

/// @brief Matches every argument. See cest::anything().
class AnythingMatcher : public detail::ArgMatcherBase {
public:
  /// @brief Accepts the argument.
  /// @return Always true.
  template <typename Actual> bool matches(const Actual &) const { return true; }

  /// @brief Its name in failure messages.
  /// @return "anything".
  std::string description() const { return "anything"; }

  /// @brief Prints the description.
  /// @param os The stream.
  /// @param m The matcher.
  /// @return `os`.
  friend std::ostream &operator<<(std::ostream &os, const AnythingMatcher &m) {
    return os << m.description();
  }
};

/// @brief Matches any argument of type `T` (or that converts to `T`). See
/// cest::any<T>().
template <typename T> class AnyMatcher : public detail::ArgMatcherBase {
public:
  /// @brief Accepts the argument; a type that does not convert to `T` does
  /// not compile.
  /// @return Always true.
  template <typename Actual> bool matches(const Actual &) const {
    static_assert(std::is_convertible_v<const Actual &, T>,
                  "cest::any<T>(): the argument of the mock does not "
                  "convert to T");
    return true;
  }

  /// @brief Its name in failure messages.
  /// @return E.g. "any<int>".
  std::string description() const {
    return "any<" + ::cest::TypeName<T>::name() + ">";
  }

  /// @brief Prints the description.
  /// @param os The stream.
  /// @param m The matcher.
  /// @return `os`.
  friend std::ostream &operator<<(std::ostream &os, const AnyMatcher &m) {
    return os << m.description();
  }
};

/// @brief Matches the arguments for which a predicate returns true. See
/// cest::that<T>().
template <typename T> class ThatMatcher : public detail::ArgMatcherBase {
public:
  /// @brief A matcher for `predicate`.
  /// @param predicate Decides whether an argument matches.
  /// @param description Names it in failure messages.
  ThatMatcher(std::function<bool(const T &)> predicate, std::string description)
      : Predicate(std::move(predicate)), Description(std::move(description)) {}

  /// @brief Runs the predicate.
  /// @param actual The recorded argument.
  /// @return What the predicate returned.
  template <typename Actual> bool matches(const Actual &actual) const {
    static_assert(std::is_convertible_v<const Actual &, const T &>,
                  "cest::that<T>(): the argument of the mock does not "
                  "convert to T");
    return Predicate(actual);
  }

  /// @brief Its name in failure messages.
  /// @return "that(<description>)".
  std::string description() const { return "that(" + Description + ")"; }

  /// @brief Prints the description.
  /// @param os The stream.
  /// @param m The matcher.
  /// @return `os`.
  friend std::ostream &operator<<(std::ostream &os, const ThatMatcher &m) {
    return os << m.description();
  }

private:
  std::function<bool(const T &)> Predicate;
  std::string Description;
};

/// @brief An argument matcher that accepts any value.
/// @return The matcher.
inline AnythingMatcher anything() { return {}; }

/// @brief An argument matcher that accepts any value of type `T`. Types are
/// checked at compile time: the mock's argument must convert to `T`.
/// @tparam T The expected type.
/// @return The matcher.
template <typename T> AnyMatcher<T> any() { return {}; }

/**
 * @brief An argument matcher that accepts the values for which `predicate`
 * returns true.
 * @tparam T The argument's type.
 * @param predicate Called with the argument as `const T&`.
 * @param description Names it in failure messages: `that(<description>)`.
 * @return The matcher.
 */
template <typename T, typename Predicate>
ThatMatcher<T> that(Predicate predicate,
                    std::string description = "predicate") {
  return ThatMatcher<T>(std::function<bool(const T &)>(std::move(predicate)),
                        std::move(description));
}

namespace detail {

/**
 * @brief One recorded argument against one expected argument: a matcher
 * decides, anything else is converted to the argument's type and compared
 * with ==.
 * @param actual The recorded argument.
 * @param expected A matcher or a value.
 * @return Whether they match.
 */
template <typename Actual, typename Expected>
bool argumentMatches(const Actual &actual, const Expected &expected) {
  if constexpr (IsArgMatcher<Expected>) {
    return expected.matches(actual);
  } else if constexpr (std::is_same_v<Actual, Expected>) {
    return actual == expected;
  } else {
    static_assert(std::is_constructible_v<Actual, const Expected &>,
                  "toHaveBeenCalledWith: an expected argument does not "
                  "convert to the type of the mock's argument");
    return actual == static_cast<Actual>(expected);
  }
}

/**
 * @brief Whether a recorded call matches the expected arguments, argument by
 * argument.
 * @param call The recorded arguments.
 * @param want The expected arguments or matchers.
 * @return True when every argument matches.
 */
template <typename Call, typename... Expected, std::size_t... I>
bool callMatches(const Call &call, const std::tuple<const Expected &...> &want,
                 std::index_sequence<I...>) {
  return (argumentMatches(std::get<I>(call), std::get<I>(want)) && ...);
}

} // namespace detail

} // namespace cest

#endif // CEST_MOCKS_ARG_MATCHERS_HPP
