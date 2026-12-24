#ifndef CEST_CORE_HPP
#define CEST_CORE_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/core.hpp
 * @brief The core of Cest: expectations and their matchers, the Runner,
 * describe / it / hooks, and the main entry point.
 */
#include "cest/type_traits.hpp"

#include "cest/types.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include "cest/utils/colors.hpp"

#include "cest/utils/diff.hpp"

#include "cest/reporters/i_reporter.hpp"

#include "cest/reporters/console_reporter.hpp"

#include "cest/reporters/junit_reporter.hpp"

#include "cest/reporters/summary_reporter.hpp"

#include "cest/reporters/github_reporter.hpp"

#include "cest/reporters/json_reporter.hpp"

#include "cest/reporters/tap_reporter.hpp"

#include "cest/utils/test_path.hpp"

#include "cest/utils/float_compare.hpp"
#include "cest/utils/type_name.hpp"

#include "cest/utils/ordering.hpp"

#include "cest/utils/failure_cache.hpp"

#include "cest/cli.hpp"

#include "cest/core/arguments.hpp"
#include "cest/core/async.hpp"
#include "cest/core/child_protocol.hpp"
#include "cest/core/death_test.hpp"
#include "cest/core/dsl.hpp"
#include "cest/core/expect.hpp"
#include "cest/core/failure.hpp"
#include "cest/core/global_hooks.hpp"
#include "cest/core/info.hpp"
#include "cest/core/leak_window.hpp"
#include "cest/core/printers.hpp"
#include "cest/core/runner.hpp"

#include "cest/macros/suite.hpp"
#include "cest/macros/unique_name.hpp"

#include "cest/utils/crash_handler.hpp"

#include "cest/utils/process.hpp"
#include "cest/utils/snapshot.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cest/utils/source_location.hpp"
#include "cest/utils/windows.hpp"

/// Each CEST_MATCHER for a type inherits the expectation that expect() returned
/// for that type until now (the built-in one, or the previous CEST_MATCHER),
/// and takes the next detail::Rank. So any number of matchers can be defined
/// for one type, and all of them are available on `expect(value)`. Define
/// them before the first expect() on that type in the translation unit.
#define CEST_MATCHER(Name, Type, Predicate, Description)                       \
  struct CEST_CAT(Tag_, Name) {};                                              \
  namespace cest {                                                             \
  template <>                                                                  \
  struct has_matcher<Type, CEST_CAT(Tag_, Name)> : std::true_type {};          \
  namespace detail {                                                           \
  using CEST_CAT(CestMatcherBase_, Name) =                                     \
      decltype(::cest::detail::expectImpl(                                     \
          std::declval<Type>(),                                                \
          ::cest::detail::Rank<::cest::detail::MaxMatcherRank>{}));            \
  }                                                                            \
  class CEST_CAT(Expectation, Name)                                            \
      : public ::cest::detail::CEST_CAT(CestMatcherBase_, Name) {              \
    using Base = ::cest::detail::CEST_CAT(CestMatcherBase_, Name);             \
                                                                               \
  public:                                                                      \
    using Base::Base;                                                          \
                                                                               \
    static constexpr int CestMatcherLevel = Base::CestMatcherLevel + 1;        \
    static_assert(CestMatcherLevel <= ::cest::detail::MaxMatcherRank,          \
                  "too many CEST_MATCHERs for one type");                      \
                                                                               \
    CEST_CAT(Expectation, Name) Not() const {                                  \
      CEST_CAT(Expectation, Name) negated(*this);                              \
      negated.Negated = !this->Negated;                                        \
      return negated;                                                          \
    }                                                                          \
                                                                               \
    void Name() const {                                                        \
      auto pred = Predicate;                                                   \
      bool r = pred(this->Value);                                              \
      if (r == this->Negated)                                                  \
        this->fail(#Name, Description);                                        \
    }                                                                          \
  };                                                                           \
  namespace detail {                                                           \
  template <typename T>                                                        \
    requires HasMatcher<std::decay_t<T>, CEST_CAT(Tag_, Name)>                 \
  CEST_CAT(Expectation, Name)                                                  \
  expectImpl(T &&value, Rank<CEST_CAT(Expectation, Name)::CestMatcherLevel>) { \
    if constexpr (std::is_lvalue_reference_v<T> &&                             \
                  std::is_same_v<std::remove_cvref_t<T>, Type>) {              \
      return CEST_CAT(Expectation, Name)(static_cast<const Type &>(value));    \
    } else {                                                                   \
      return CEST_CAT(Expectation, Name)(Type(std::forward<T>(value)));        \
    }                                                                          \
  }                                                                            \
  }                                                                            \
  }

/// A CEST_MATCHER that takes arguments:
///
///   CEST_MATCHER_ARGS(toBeWithin, int, (int low, int high),
///                     [](int v, int low, int high) {
///                       return low <= v && v <= high;
///                     },
///                     "value within range");
///   expect(5).toBeWithin(1, 10);
///
/// `Parameters` is the parenthesised parameter list of the matcher. The
/// arguments are converted to those types, stored, and passed to `Predicate`
/// after the value. A failure prints them: `expect(42).toBeWithin(1, 10)`,
/// with `Description` on the next line. Matchers with and without
/// arguments stack on the same type, in any order.
#define CEST_MATCHER_ARGS(Name, Type, Parameters, Predicate, Description)      \
  struct CEST_CAT(Tag_, Name) {};                                              \
  namespace cest {                                                             \
  template <>                                                                  \
  struct has_matcher<Type, CEST_CAT(Tag_, Name)> : std::true_type {};          \
  namespace detail {                                                           \
  using CEST_CAT(CestMatcherBase_, Name) =                                     \
      decltype(::cest::detail::expectImpl(                                     \
          std::declval<Type>(),                                                \
          ::cest::detail::Rank<::cest::detail::MaxMatcherRank>{}));            \
  }                                                                            \
  class CEST_CAT(Expectation, Name)                                            \
      : public ::cest::detail::CEST_CAT(CestMatcherBase_, Name) {              \
    using Base = ::cest::detail::CEST_CAT(CestMatcherBase_, Name);             \
    using CestParameters =                                                     \
        typename ::cest::detail::ParameterTuple<void Parameters>::type;        \
                                                                               \
  public:                                                                      \
    using Base::Base;                                                          \
                                                                               \
    static constexpr int CestMatcherLevel = Base::CestMatcherLevel + 1;        \
    static_assert(CestMatcherLevel <= ::cest::detail::MaxMatcherRank,          \
                  "too many CEST_MATCHERs for one type");                      \
                                                                               \
    CEST_CAT(Expectation, Name) Not() const {                                  \
      CEST_CAT(Expectation, Name) negated(*this);                              \
      negated.Negated = !this->Negated;                                        \
      return negated;                                                          \
    }                                                                          \
                                                                               \
    template <typename... CestArgs>                                            \
      requires std::is_constructible_v<CestParameters, CestArgs &&...>         \
    void Name(CestArgs &&...arguments) const {                                 \
      const CestParameters stored(std::forward<CestArgs>(arguments)...);       \
      auto pred = Predicate;                                                   \
      const bool r = std::apply(                                               \
          [&](const auto &...items) -> bool {                                  \
            return pred(this->Value, items...);                                \
          },                                                                   \
          stored);                                                             \
      if (r == this->Negated)                                                  \
        this->fail(#Name, ::cest::detail::joinArguments(stored), Description); \
    }                                                                          \
  };                                                                           \
  namespace detail {                                                           \
  template <typename T>                                                        \
    requires HasMatcher<std::decay_t<T>, CEST_CAT(Tag_, Name)>                 \
  CEST_CAT(Expectation, Name)                                                  \
  expectImpl(T &&value, Rank<CEST_CAT(Expectation, Name)::CestMatcherLevel>) { \
    if constexpr (std::is_lvalue_reference_v<T> &&                             \
                  std::is_same_v<std::remove_cvref_t<T>, Type>) {              \
      return CEST_CAT(Expectation, Name)(static_cast<const Type &>(value));    \
    } else {                                                                   \
      return CEST_CAT(Expectation, Name)(Type(std::forward<T>(value)));        \
    }                                                                          \
  }                                                                            \
  }                                                                            \
  }

#include "cest/bench.hpp"
#include "cest/property.hpp"

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define CEST_UNDER_ALLOCATOR_SANITIZER_ 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) ||     \
    __has_feature(memory_sanitizer)
#define CEST_UNDER_ALLOCATOR_SANITIZER_ 1
#endif
#endif

#if defined(CEST_LEAK_DETECTION) && !defined(CEST_LEAK_DETECTION_DEFINED_)
#define CEST_LEAK_DETECTION_DEFINED_
#include "cest/utils/leak_detection.hpp"
#endif

#ifdef CEST_MAIN
int main(int argc, char **argv) {
  // UTF-8 arguments on Windows too, so --exact / --filter match non-ASCII
  // test names.
  const auto args = ::cest::cli::utf8Arguments(argc, argv);
  std::vector<const char *> pointers;
  for (const auto &arg : args)
    pointers.push_back(arg.c_str());
  return ::cest::Runner::instance().run(static_cast<int>(pointers.size()),
                                        pointers.data());
}
#endif // CEST_MAIN

#endif // CEST_CORE_HPP