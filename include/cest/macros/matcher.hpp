#ifndef CEST_MACROS_MATCHER_HPP
#define CEST_MACROS_MATCHER_HPP

/**
 * @file cest/macros/matcher.hpp
 * @brief Custom matchers: CEST_MATCHER and CEST_MATCHER_ARGS.
 */

#include "cest/core/arguments.hpp"
#include "cest/core/expect.hpp"
#include "cest/macros/unique_name.hpp"
#include "cest/type_traits.hpp"

#include <tuple>
#include <type_traits>
#include <utility>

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

#endif // CEST_MACROS_MATCHER_HPP
