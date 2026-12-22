#ifndef CEST_MOCKS_ARG_MATCHERS_HPP
#define CEST_MOCKS_ARG_MATCHERS_HPP
// -*- C++ -*- Header-only

/**
 * @file include/cest/mocks/arg_matchers.hpp
 * Argument matchers for the call assertions of mocks:
 *
 * @code
 * expect(send).toHaveBeenCalledWith(cest::any<std::string>(),
 *                                   cest::that<int>([](int n) { return n > 0;
 * }, "positive")); expect(log).toHaveBeenCalledWith(cest::anything(), 42);
 * @endcode
 *
 * Each one stands for one argument. Literal arguments keep comparing with
 * `==`.
 */

#include <functional>
#include <ostream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cest {

namespace detail {

/// Base of every argument matcher, so call assertions can tell them from
/// literal arguments.
struct ArgMatcherBase {};

template <typename T>
inline constexpr bool IsArgMatcher =
    std::is_base_of_v<ArgMatcherBase, std::decay_t<T>>;

/// A readable name for `T`, taken from the compiler's function signature:
/// `int`, `std::string`, `my::Order`.
template <typename T> std::string typeName() {
  if constexpr (std::is_same_v<T, std::string>) {
    return "std::string";
  } else if constexpr (std::is_same_v<T, std::string_view>) {
    return "std::string_view";
  } else {
#if defined(_MSC_VER) && !defined(__clang__)
    std::string_view name = __FUNCSIG__;
    const std::string_view start = "typeName<";
    const std::string_view end = ">(void)";
#else
    std::string_view name = __PRETTY_FUNCTION__;
    const std::string_view start = "T = ";
    const std::string_view end = "]";
#endif
    const auto from = name.find(start);
    if (from == std::string_view::npos)
      return "T";
    name.remove_prefix(from + start.size());
    const auto to = name.rfind(end);
    if (to != std::string_view::npos)
      name = name.substr(0, to);
    // GCC: "int; std::string = ..." when the signature has more parameters.
    const auto semicolon = name.find(';');
    if (semicolon != std::string_view::npos)
      name = name.substr(0, semicolon);
    std::string out(name);
    for (const char *prefix : {"class ", "struct ", "enum "}) {
      const std::string p(prefix);
      if (out.rfind(p, 0) == 0)
        out.erase(0, p.size());
    }
    return out;
  }
}

} // namespace detail

/// Matches every argument. See cest::anything().
class AnythingMatcher : public detail::ArgMatcherBase {
public:
  template <typename Actual> bool matches(const Actual &) const { return true; }

  std::string description() const { return "anything"; }

  friend std::ostream &operator<<(std::ostream &os, const AnythingMatcher &m) {
    return os << m.description();
  }
};

/// Matches any argument of type `T` (or that converts to `T`). See
/// cest::any<T>().
template <typename T> class AnyMatcher : public detail::ArgMatcherBase {
public:
  template <typename Actual> bool matches(const Actual &) const {
    static_assert(std::is_convertible_v<const Actual &, T>,
                  "cest::any<T>(): the argument of the mock does not "
                  "convert to T");
    return true;
  }

  std::string description() const {
    return "any<" + detail::typeName<T>() + ">";
  }

  friend std::ostream &operator<<(std::ostream &os, const AnyMatcher &m) {
    return os << m.description();
  }
};

/// Matches the arguments for which a predicate returns true. See
/// cest::that<T>().
template <typename T> class ThatMatcher : public detail::ArgMatcherBase {
public:
  ThatMatcher(std::function<bool(const T &)> predicate, std::string description)
      : Predicate(std::move(predicate)), Description(std::move(description)) {}

  template <typename Actual> bool matches(const Actual &actual) const {
    static_assert(std::is_convertible_v<const Actual &, const T &>,
                  "cest::that<T>(): the argument of the mock does not "
                  "convert to T");
    return Predicate(actual);
  }

  std::string description() const { return "that(" + Description + ")"; }

  friend std::ostream &operator<<(std::ostream &os, const ThatMatcher &m) {
    return os << m.description();
  }

private:
  std::function<bool(const T &)> Predicate;
  std::string Description;
};

/// An argument matcher that accepts any value.
inline AnythingMatcher anything() { return {}; }

/// An argument matcher that accepts any value of type `T`. Types are checked
/// at compile time: the mock's argument must convert to `T`.
template <typename T> AnyMatcher<T> any() { return {}; }

/// An argument matcher that accepts the values for which `predicate`
/// returns true. `description` names it in failure messages:
/// `that(<description>)`.
template <typename T, typename Predicate>
ThatMatcher<T> that(Predicate predicate,
                    std::string description = "predicate") {
  return ThatMatcher<T>(std::function<bool(const T &)>(std::move(predicate)),
                        std::move(description));
}

namespace detail {

/// One recorded argument against one expected argument: a matcher decides,
/// anything else is converted to the argument's type and compared with ==.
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

/// Whether the recorded call `call` matches `expected`, argument by
/// argument.
template <typename Call, typename... Expected, std::size_t... I>
bool callMatches(const Call &call, const std::tuple<const Expected &...> &want,
                 std::index_sequence<I...>) {
  return (argumentMatches(std::get<I>(call), std::get<I>(want)) && ...);
}

} // namespace detail

} // namespace cest

#endif // CEST_MOCKS_ARG_MATCHERS_HPP
