#ifndef CEST_CORE_EXPECT_HPP
#define CEST_CORE_EXPECT_HPP

/**
 * @file cest/core/expect.hpp
 * @brief cest::expect() and its matchers, softExpect(), soft() and
 * PartialType.
 *
 * toMatchSnapshot(), the future matchers and the death matchers call functions
 * that need the Runner: they are declared here and defined after it.
 */

#include "cest/core/async.hpp"
#include "cest/core/failure.hpp"
#include "cest/core/printers.hpp"
#include "cest/type_traits.hpp"
#include "cest/types.hpp"
#include "cest/utils/diff.hpp"
#include "cest/utils/float_compare.hpp"
#include "cest/utils/source_location.hpp"

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cest {

namespace detail {

/// @brief Whether `str` ends with `suffix`.
/// @param str Any text.
/// @param suffix The ending to look for.
/// @return True when it does.
inline bool endsWith(const std::string &str, const std::string &suffix) {
  if (str.length() < suffix.length())
    return false;
  return str.compare(str.length() - suffix.length(), suffix.length(), suffix) ==
         0;
}
} // namespace detail

/**
 * @brief The fields toMatchObject() checks; the others are ignored.
 *
 * @code
 * expect(user).toMatchObject(
 *     cest::PartialType<User>{}.field(&User::age, 30));
 * @endcode
 */
template <typename T> class PartialType {
  struct FieldCheck {
    std::function<bool(const T &)> predicate;
    std::function<std::string(const T &)> describe;
  };

public:
  /// @brief Expects the field `ptr` to equal `value`.
  /// @param ptr The field, as `&T::field`.
  /// @param value Its expected value; it needs operator== and operator<<.
  /// @return This builder, to chain the fields.
  template <typename FieldType>
  PartialType &field(FieldType T::*ptr, FieldType value) {
    Checks.push_back({[ptr, value](const T &obj) { return obj.*ptr == value; },
                      [ptr, value](const T &obj) {
                        std::ostringstream os;
                        os << " expected: " << value << "\n"
                           << " received: " << obj.*ptr;
                        return os.str();
                      }});
    return *this;
  }

  /// @brief Checks the fields in the order they were given.
  /// @param obj The object.
  /// @return The expected and received values of the first field that
  ///         differs, or nothing.
  std::optional<std::string> firstFailure(const T &obj) const {
    for (auto &check : Checks) {
      if (!check.predicate(obj))
        return check.describe(obj);
    }
    return std::nullopt;
  }

private:
  std::vector<FieldCheck> Checks;
};

namespace detail {

/**
 * @brief The value given to expect().
 *
 * An lvalue is not copied: the expectation refers to the caller's object,
 * which outlives the `expect(x).matcher(...)` expression. That is what lets
 * move-only types (`std::unique_ptr`) and large containers be checked without
 * a copy. An rvalue (`expect(f())`) is moved into the expectation: inline
 * when it is small and trivially copyable, on the heap otherwise. Copies of
 * the expectation (`.Not()`) share that storage.
 */
template <typename T> class StoredValue {
  static constexpr bool Small =
      std::is_trivially_copyable_v<T> && sizeof(T) <= 4 * sizeof(void *);
  struct NoLocal {};

public:
  /// @brief Refers to the caller's object.
  /// @param ref It must outlive the expectation.
  explicit StoredValue(const T &ref) : Ptr(&ref) {}

  /// @brief Takes a temporary.
  /// @param value Moved inline or to the heap.
  explicit StoredValue(T &&value) {
    if constexpr (Small) {
      Local.emplace(std::move(value));
      Ptr = &*Local;
    } else {
      Owned = std::make_shared<T>(std::move(value));
      Ptr = Owned.get();
    }
  }

  /// @brief Shares the storage of `other`.
  /// @param other The value of the expectation copied.
  StoredValue(const StoredValue &other)
      : Owned(other.Owned), Local(other.Local), Ptr(other.Ptr) {
    if constexpr (Small) {
      if (Local)
        Ptr = &*Local;
    }
  }

  StoredValue &operator=(const StoredValue &) = delete;

  /// @brief The value.
  /// @return A reference to it.
  const T &get() const { return *Ptr; }

private:
  std::shared_ptr<T> Owned;
  std::conditional_t<Small, std::optional<T>, NoLocal> Local;
  const T *Ptr = nullptr;
};

/// `char *` / `const char *`: compared by content, not by address.
template <typename T>
concept CString = std::is_same_v<std::decay_t<T>, const char *> ||
                  std::is_same_v<std::decay_t<T>, char *>;

/// std::unordered_set, std::unordered_map and the like: two equal ones may
/// iterate in different orders.
template <typename T>
concept UnorderedContainer =
    is_container_v<T> && requires { typename T::hasher; };

/// `a < b`. Integers are compared by value, whatever their signedness.
/// @param a A number.
/// @param b Another number.
/// @return Whether a is less than b.
template <typename A, typename B> bool valueLess(const A &a, const B &b) {
  // The unary + promotes bool and the character types, which std::cmp_less
  // rejects.
  if constexpr (std::integral<A> && std::integral<B>) {
    return std::cmp_less(+a, +b);
  } else
    return a < b;
}

/// `a <= b`, like valueLess(). Not `!(b < a)`: that is true for NaN.
/// @param a A number.
/// @param b Another number.
/// @return Whether a is less than or equal to b.
template <typename A, typename B> bool valueLessEqual(const A &a, const B &b) {
  if constexpr (std::integral<A> && std::integral<B>) {
    return std::cmp_less_equal(+a, +b);
  } else
    return a <= b;
}

/// `a == b`, except for two C strings, which are compared by content (two
/// null pointers are equal, a null pointer equals no string), and two
/// integers, compared by value whatever their signedness.
/// @param a The received value.
/// @param b The expected value.
/// @return Whether they are equal.
template <typename A, typename B> bool valueEquals(const A &a, const B &b) {
  if constexpr (CString<A> && CString<B>) {
    const bool nullA = isNullCString(a);
    const bool nullB = isNullCString(b);
    if (nullA || nullB)
      return nullA && nullB;
    return std::strcmp(a, b) == 0;
  } else if constexpr (std::integral<A> && std::integral<B>) {
    return std::cmp_equal(+a, +b);
  } else
    return a == b;
}

} // namespace detail

namespace detail {

/// toMatchSnapshot: compare `value` with the snapshot `name` (or the next
/// number) of the running test, writing or updating it as the options say.
/// The details of a failure, or nothing. Defined after Runner.
/// @param value The printed value (see snapshotText()).
/// @param name The snapshot's name; empty numbers it.
/// @param where The `expect()` call.
/// @return The details of a failure, or nothing.
std::optional<std::string> matchSnapshot(const std::string &value,
                                         const std::string &name,
                                         const SourceLocation &where);

} // namespace detail

/**
 * @brief The base of every expectation: the value, `.Not()`, the location,
 * soft mode, toMatchSnapshot() and the failure message.
 * @tparam Actual The type of the value given to expect().
 * @tparam Derived The expectation class (CRTP), returned by Not().
 */
template <typename Actual, typename Derived> class AbsExpectation {
public:
  /// @brief An expectation on the caller's object (not copied).
  /// @param value It must outlive the expectation.
  /// @param negated True after `.Not()`.
  AbsExpectation(const Actual &value, bool negated = false)
      : Stored(value), Value(Stored.get()), Negated(negated) {}

  /// @brief An expectation on a temporary (moved into it).
  /// @param value The value.
  /// @param negated True after `.Not()`.
  AbsExpectation(Actual &&value, bool negated = false)
      : Stored(std::move(value)), Value(Stored.get()), Negated(negated) {}

  /// @brief A copy that shares the value.
  /// @param other The expectation to copy.
  AbsExpectation(const AbsExpectation &other)
      : Stored(other.Stored), Value(Stored.get()), Negated(other.Negated),
        Where(other.Where), Soft(other.Soft) {}

  AbsExpectation &operator=(const AbsExpectation &) = delete;

  virtual ~AbsExpectation() = default;

  /// @brief The negated expectation: `expect(x).Not().toBe(y)`.
  /// @return A copy whose matchers pass when they would fail.
  Derived Not() const {
    Derived negated(static_cast<const Derived &>(*this));
    static_cast<AbsExpectation &>(negated).Negated = !this->Negated;
    return negated;
  }

  /// Where the `expect()` call is, reported with a failure. expect() sets it;
  /// a helper can pass its own caller's location to expect() instead.
  /// @param where The location.
  void setLocation(const detail::SourceLocation &where) { Where = where; }

  /// @brief Where the `expect()` call is.
  /// @return Its location.
  const detail::SourceLocation &location() const { return Where; }

  /// A soft expectation records its failure and lets the test go on; the
  /// test fails at its end (see cest::softExpect).
  /// @param soft True for a soft expectation.
  void setSoft(bool soft) { Soft = soft; }

  /// Compare the value with the snapshot stored for this test, next to the
  /// test file in `__snapshots__/<file>.snap`; the first run writes it.
  /// Unnamed snapshots are numbered in the order of the calls. See README,
  /// "Snapshot testing".
  /// @param name The snapshot's name; empty numbers it.
  void toMatchSnapshot(const std::string &name = std::string()) const {
    if (this->Negated)
      return this->raise(
          AssertionError("toMatchSnapshot() cannot be negated", this->Where));
    const auto failure = detail::matchSnapshot(
        detail::snapshotText(this->Value), name, this->Where);
    if (failure)
      this->fail("toMatchSnapshot",
                 name.empty() ? std::string() : detail::toStringSafe(name),
                 *failure);
  }

protected:
  detail::StoredValue<Actual> Stored; ///< Holds the value.
  const Actual &Value;                ///< The value given to expect().
  bool Negated;                       ///< After `.Not()`.
  detail::SourceLocation Where{};     ///< The `expect()` call.
  bool Soft = false;                  ///< See setSoft().

  /// @brief Throw `error`, or record it when the expectation is soft.
  /// @param error The failure.
  void raise(const AssertionError &error) const {
    detail::raiseFailure(error, Soft);
  }

  /// `details` is an optional explanation (a diff) printed on the lines after
  /// the `expect(...).matcher(...)` summary.
  /// @param matcher The matcher's name.
  /// @param expected What it was given, printed.
  /// @param details The lines under the summary; may be empty.
  void fail(const char *matcher, const std::string &expected,
            const std::string &details = std::string()) const {
    std::ostringstream os;
    os << "expect(" << detail::truncateValue(detail::toStringSafe(this->Value))
       << ")" << (this->Negated ? ".not." : ".") << matcher << "("
       << detail::truncateValue(expected) << ")";
    if (!details.empty())
      os << "\n  " << details;
    this->raise(AssertionError(os.str(), this->Where));
  }
};

/**
 * @brief The matchers of `expect(value)`: equality, comparisons, floats,
 * strings, containers, objects and futures. Returned by expect().
 * @tparam Actual The type of the value.
 */
template <typename Actual>
class Expectation : public AbsExpectation<Actual, Expectation<Actual>> {
public:
  using AbsExpectation<Actual, Expectation<Actual>>::AbsExpectation;

  /// Number of CEST_MATCHERs layered on top of this class for `Actual`.
  static constexpr int CestMatcherLevel = 0;

  /// A std::future or std::shared_future that becomes ready, within the
  /// test's timeout, with a value equal to `expected`.
  /// @param expected The value it should resolve to.
  template <typename Expected>
    requires detail::IsFuture<Actual>::value
  void resolvesTo(const Expected &expected) const {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &value) {
      outcome = "resolved to " + detail::toStringSafe(value);
      return detail::valueEquals(value, expected);
    });
    if (ok == this->Negated)
      futureFail("resolvesTo", detail::toStringSafe(expected), outcome);
  }

  /// A future that becomes ready with a value (or, for std::future<void>,
  /// without an exception), whatever the value.
  void resolves() const
    requires detail::IsFuture<Actual>::value
  {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &) {
      outcome = "it resolved";
      return true;
    });
    if (ok == this->Negated)
      futureFail("resolves", "", outcome);
  }

  /// @brief A future that becomes ready with a value for which `predicate`
  /// holds.
  /// @param predicate Called with the value.
  template <typename Predicate>
    requires detail::IsFuture<Actual>::value
  void resolvesToSatisfy(Predicate predicate) const {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &value) {
      outcome = "resolved to " + detail::toStringSafe(value);
      return static_cast<bool>(predicate(value));
    });
    if (ok == this->Negated)
      futureFail("resolvesToSatisfy", "<predicate>", outcome);
  }

  /// A future that becomes ready with an exception of type `E` (or derived
  /// from it).
  template <typename E>
    requires detail::IsFuture<Actual>::value
  void rejectsWith() const {
    std::string outcome;
    bool ok = false;
    auto &future = const_cast<Actual &>(this->Value);
    if (!future.valid()) {
      outcome = "the future has no shared state";
    } else if (future.wait_for(detail::asyncWaitLimit()) !=
               std::future_status::ready) {
      outcome = "it was not ready after " +
                std::to_string(detail::asyncWaitLimit().count()) + " ms";
    } else {
      std::exception_ptr thrown;
      try {
        future.get();
        outcome = "it resolved";
      } catch (...) {
        thrown = std::current_exception();
      }
      if (thrown) {
        // Two steps, so that E may be std::exception itself.
        try {
          std::rethrow_exception(thrown);
        } catch (const E &) {
          ok = true;
        } catch (...) {
          try {
            std::rethrow_exception(thrown);
          } catch (const std::exception &e) {
            outcome = std::string("it threw another exception: ") + e.what();
          } catch (...) {
            outcome = "it threw another exception";
          }
        }
      }
    }
    if (ok == this->Negated)
      futureFail("rejectsWith", detail::typeName<E>(),
                 ok ? "it threw " + detail::typeName<E>() : outcome);
  }

  /**
   * @brief Passes when the value equals `expected` with ==. Floating-point
   * values are compared by value, but NaN is NaN and 0.0 is not -0.0;
   * C strings by content.
   * @param expected The expected value.
   */
  template <typename Expected> void toBe(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = detail::sameFloat(this->Value, expected);
    } else {
      eq = detail::valueEquals(this->Value, expected);
    }
    if (eq == this->Negated)
      this->fail("toBe", detail::toStringSafe(expected), diffFor(expected));
  }

  /// @brief Same as toBe(): equality with ==, but NaN is NaN and 0.0 is not
  /// -0.0.
  /// @param expected The expected value.
  template <typename Expected> void toEqual(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = detail::sameFloat(this->Value, expected);
    } else {
      eq = detail::valueEquals(this->Value, expected);
    }
    if (eq == this->Negated)
      this->fail("toEqual", detail::toStringSafe(expected), diffFor(expected));
  }

  /// @brief Passes when the value and `expected` have the same type and are
  /// equal, containers element by element.
  /// @param expected The expected value.
  template <typename Expected>
  void toStrictEqual(const Expected &expected) const {
    using A = std::remove_cv_t<std::remove_reference_t<Actual>>;
    using E = std::remove_cv_t<std::remove_reference_t<Expected>>;

    constexpr bool bothCStrings = detail::CString<A> && detail::CString<E>;
    if constexpr (!std::is_same_v<A, E> && !bothCStrings) {
      if (!this->Negated)
        this->fail("toStrictEqual", detail::toStringSafe(expected));
      return;
    } else {
      bool eq = deepEqual(this->Value, expected);

      if (eq == this->Negated) {
        this->fail("toStrictEqual", detail::toStringSafe(expected),
                   diffFor(expected));
      }
    }
  }

  /// @brief Passes when the value converts to true.
  void toBeTruthy() const {
    bool t = static_cast<bool>(this->Value);
    if (t == this->Negated)
      this->fail("toBeTruthy", "truthy value");
  }

  /// @brief Passes when the value converts to false.
  void toBeFalsy() const {
    bool t = static_cast<bool>(this->Value);
    if ((!t) == this->Negated)
      this->fail("toBeFalsy", "falsy value");
  }

  //
  // Numeric Matchers
  //

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is greater than `expected`.
  /// @param expected The number to compare with.
  void toBeGreaterThan(const Expected &expected) const {
    bool r = detail::valueLess(expected, this->Value);
    if (r == this->Negated)
      this->fail("toBeGreaterThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is greater than or equal to `expected`.
  /// @param expected The number to compare with.
  void toBeGreaterThanOrEqual(const Expected &expected) const {
    bool r = detail::valueLessEqual(expected, this->Value);
    if (r == this->Negated)
      this->fail("toBeGreaterThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is less than `expected`.
  /// @param expected The number to compare with.
  void toBeLessThan(const Expected &expected) const {
    bool r = detail::valueLess(this->Value, expected);
    if (r == this->Negated)
      this->fail("toBeLessThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is less than or equal to `expected`.
  /// @param expected The number to compare with.
  void toBeLessThanOrEqual(const Expected &expected) const {
    bool r = detail::valueLessEqual(this->Value, expected);
    if (r == this->Negated)
      this->fail("toBeLessThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when |value - expected| < 10^-precision / 2, like Jest.
  /// @param expected The expected value.
  /// @param precision The number of decimal digits to check.
  void toBeCloseTo(const float &expected, const uint8_t &precision = 2) {
    float tolerance = std::pow(10.f, static_cast<float>(-precision)) / 2.0f;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when |value - expected| < 10^-precision / 2, like Jest.
  /// @param expected The expected value.
  /// @param precision The number of decimal digits to check.
  void toBeCloseTo(const double &expected, const uint8_t &precision = 2) {
    double tolerance = std::pow(10.0, -static_cast<int>(precision)) / 2.0;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  /// |value - expected| <= margin. On a container of floating-point
  /// values, element by element against a container of expected values.
  /// @param expected A number, or a container of them.
  /// @param margin The largest difference allowed.
  template <typename Expected, typename Margin>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinAbsolute(const Expected &expected,
                          const Margin &margin) const {
    compareFloats("toBeWithinAbsolute", expected,
                  detail::fullPrecision(static_cast<long double>(margin)),
                  [&margin](auto a, auto b) {
                    using T = decltype(a);
                    return detail::withinAbsolute(a, b, static_cast<T>(margin));
                  });
  }

  /// |value - expected| <= epsilon * max(|value|, |expected|), element by
  /// element on containers.
  /// @param expected A number, or a container of them.
  /// @param epsilon The largest relative difference allowed.
  template <typename Expected, typename Epsilon>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinRelative(const Expected &expected,
                          const Epsilon &epsilon) const {
    compareFloats("toBeWithinRelative", expected,
                  detail::fullPrecision(static_cast<long double>(epsilon)),
                  [&epsilon](auto a, auto b) {
                    using T = decltype(a);
                    return detail::withinRelative(a, b,
                                                  static_cast<T>(epsilon));
                  });
  }

  /// At most `ulps` representable values between value and expected,
  /// element by element on containers. ±0 are 0 ULPs apart.
  /// @param expected A number, or a container of them.
  /// @param ulps The largest distance allowed, in units in the last place.
  template <typename Expected>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinUlps(const Expected &expected, std::uint64_t ulps) const {
    compareFloats(
        "toBeWithinUlps", expected, std::to_string(ulps),
        [ulps](auto a, auto b) { return detail::withinUlps(a, b, ulps); });
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is NaN.
  void toBeNaN() {
    bool r = std::isnan(this->Value);
    if (r == this->Negated)
      this->fail("toBeNaN", "NaN");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is neither NaN nor infinite.
  void toBeFinite() {
    bool r = std::isfinite(this->Value);
    if (r == this->Negated)
      this->fail("toBeFinite", "finite");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is +∞ or -∞.
  void toBeInfinite() {
    bool r = std::isinf(this->Value);
    if (r == this->Negated)
      this->fail("toBeInfinite", "infinite");
  }

  //
  // String Matchers
  //

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string contains `sub`.
  /// @param sub The text to find.
  void toMatch(const std::string &sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + sub + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string contains `sub`.
  /// @param sub The text to find.
  void toMatch(const char *sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + std::string(sub) + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when `regex` matches part of the string.
  /// @param regex The pattern, as cest::Regex("...").
  void toMatch(const Regex &regex) {
    bool found = false;
    std::smatch matches;
    if (std::regex_search(this->Value, matches, regex.Reg)) {
      if (matches.size()) {
        found = true;
      }
    }
    if (found == this->Negated)
      this->fail("toMatch", "/" + regex.Pattern + "/");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string starts with `prefix`.
  /// @param prefix The expected beginning.
  void toStartWith(const std::string &prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string starts with `prefix`.
  /// @param prefix The expected beginning.
  void toStartWith(const char *prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string ends with `suffix`.
  /// @param suffix The expected end.
  void toEndWith(const std::string &suffix) {
    bool r = detail::endsWith(std::string(this->Value), suffix);
    if (r == this->Negated)
      this->fail("toEndWith", detail::toStringSafe(suffix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string ends with `suffix`.
  /// @param suffix The expected end.
  void toEndWith(const char *suffix) {
    bool r = detail::endsWith(std::string(this->Value), suffix);
    if (r == this->Negated)
      this->fail("toEndWith", detail::toStringSafe(suffix));
  }

  //
  // Container Matchers
  //

  template <typename Needle, typename A = Actual,
            std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when an element of the container equals `needle`.
  /// @param needle The element to find, compared with ==.
  void toContain(const Needle &needle) const {
    bool found = false;
    for (const auto &actual : this->Value) {
      if (detail::valueEquals(actual, needle)) {
        found = true;
        break;
      }
    }
    if (found == this->Negated)
      this->fail("toContain", detail::toStringSafe(needle));
  }

  template <typename A = Actual, std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when the container has `length` elements.
  /// @param length The expected size().
  void toHaveLength(const std::size_t &length) {
    bool r = this->Value.size() == length;
    if (r == this->Negated)
      this->fail("toHaveLength", detail::toStringSafe(length));
  }

  template <
      typename Expected, typename A = Actual,
      std::enable_if_t<is_container_v<A>, int> = 0,
      std::enable_if_t<std::is_convertible_v<Expected, typename A::value_type>,
                       int> = 0>
  /// @brief Passes when an element of the container equals `expected`,
  /// nested containers element by element.
  /// @param expected The element to find.
  void toContainEqual(const Expected &expected) {
    bool found = false;
    for (const auto &elem : this->Value) {
      if (deepEqual(elem, expected)) {
        found = true;
        break;
      }
    }
    if (found == this->Negated)
      this->fail("toContainEqual", detail::toStringSafe(expected));
  }

  template <typename A = Actual, std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when the container is empty.
  void toBeEmpty() {
    bool r = this->Value.empty();

    if (r == this->Negated)
      this->fail("toBeEmpty",
                 "size=" + detail::toStringSafe(this->Value.size()));
  }

  //
  // Partial Object Matchers
  //

  /// @brief Passes when every field given to `partial` has its value.
  /// @param partial The fields to check (see PartialType).
  void toMatchObject(const PartialType<Actual> &partial) const {
    auto failure = partial.firstFailure(this->Value);
    bool res = !failure.has_value();
    if (res == this->Negated)
      this->fail("toMatchObject", failure.value_or(""));
  }

private:
  /// Compare a value, or two containers element by element, with
  /// `compare(actual, expected)` (a detail::FloatComparison).
  template <typename Expected, typename Compare>
  void compareFloats(const char *matcher, const Expected &expected,
                     const std::string &tolerance,
                     const Compare &compare) const {
    if constexpr (std::is_floating_point_v<Actual>) {
      static_assert(std::is_arithmetic_v<Expected>,
                    "compare a floating-point value with a number");
      const auto expectedValue = static_cast<Actual>(expected);
      const detail::FloatComparison c = compare(this->Value, expectedValue);
      if (c.Matches == this->Negated)
        this->fail(matcher,
                   detail::fullPrecision(expectedValue) + ", " + tolerance,
                   "actual:   " + detail::fullPrecision(this->Value) +
                       "\n  expected: " + detail::fullPrecision(expectedValue) +
                       "\n  distance: " + c.Distance);
    } else {
      using T = std::remove_cvref_t<decltype(*std::begin(this->Value))>;
      std::string mismatch;
      std::size_t actualSize = 0, expectedSize = 0;
      auto e = std::begin(expected);
      const auto eEnd = std::end(expected);
      for (const auto &a : this->Value) {
        ++actualSize;
        if (e == eEnd)
          continue;
        ++expectedSize;
        const T b = static_cast<T>(*e++);
        if (!mismatch.empty())
          continue;
        const detail::FloatComparison c = compare(a, b);
        if (!c.Matches)
          mismatch = "element [" + std::to_string(actualSize - 1) +
                     "]: " + detail::fullPrecision(a) + " vs " +
                     detail::fullPrecision(b) + ", distance " + c.Distance;
      }
      for (; e != eEnd; ++e)
        ++expectedSize;
      if (actualSize != expectedSize)
        mismatch = "sizes differ: " + std::to_string(actualSize) + " vs " +
                   std::to_string(expectedSize) + " expected";
      if (mismatch.empty() == this->Negated)
        this->fail(matcher, detail::toStringSafe(expected) + ", " + tolerance,
                   mismatch.empty() ? std::string("every element is within")
                                    : mismatch);
    }
  }

  /// Wait for the future (at most the test's timeout) and pass its value
  /// to `check`. False, with `outcome` set, when it is not ready, has no
  /// state, or holds an exception.
  template <typename Check>
  bool settle(std::string &outcome, const Check &check) const {
    auto &future = const_cast<Actual &>(this->Value);
    if (!future.valid()) {
      outcome = "the future has no shared state";
      return false;
    }
    if (future.wait_for(detail::asyncWaitLimit()) !=
        std::future_status::ready) {
      outcome = "it was not ready after " +
                std::to_string(detail::asyncWaitLimit().count()) + " ms";
      return false;
    }
    try {
      if constexpr (std::is_void_v<decltype(future.get())>) {
        future.get();
        outcome = "resolved";
        return check(Unit{});
      } else {
        return check(future.get());
      }
    } catch (const std::exception &e) {
      outcome = std::string("it threw: ") + e.what();
    } catch (...) {
      outcome = "it threw an unknown exception";
    }
    return false;
  }

  /// The value of a std::future<void>.
  struct Unit {
    bool operator==(const Unit &) const = default;
  };

  /// A future cannot be printed: name the matcher and the outcome.
  void futureFail(const char *matcher, const std::string &expected,
                  const std::string &outcome) const {
    this->raise(AssertionError(
        std::string("expect(future)") + (this->Negated ? ".not." : ".") +
            matcher + "(" + detail::truncateValue(expected) + ")\n  " + outcome,
        this->Where));
  }

  template <typename T, typename U>
  inline bool deepEqual(const T &a, const U &b) const {
    if constexpr (detail::UnorderedContainer<T> && std::is_same_v<T, U>) {
      return a == b;
    } else if constexpr (is_container_v<T> && is_container_v<U>) {
      if (a.size() != b.size())
        return false;
      auto itA = a.begin();
      auto itB = b.begin();
      for (; itA != a.end(); ++itA, ++itB)
        if (!deepEqual(*itA, *itB))
          return false;
      return true;
    } else {
      return detail::valueEquals(a, b);
    }
  }

  /// Explains how `expected` differs from the value, when that is more than
  /// the two printed values already show: where two long strings diverge, or
  /// the first mismatching element of two containers. Empty otherwise.
  template <typename Expected>
  std::string diffFor(const Expected &expected) const {
    using A = std::remove_cv_t<std::remove_reference_t<Actual>>;
    using E = std::remove_cv_t<std::remove_reference_t<Expected>>;
    if constexpr (detail::StringLike<A> && detail::StringLike<E>) {
      if constexpr (detail::CString<A> || detail::CString<E>) {
        if (detail::isNullCString(this->Value) ||
            detail::isNullCString(expected))
          return std::string();
      }
      return detail::stringDiff(std::string(std::string_view(this->Value)),
                                std::string(std::string_view(expected)));
    } else if constexpr (detail::UnorderedContainer<A> &&
                         std::is_same_v<A, E>) {
      return unorderedDiff(expected);
    } else if constexpr (is_container_v<A> && is_container_v<E>) {
      return containerDiff(expected);
    } else {
      return std::string();
    }
  }

  /// containerDiff() for an unordered container, where an index means nothing:
  /// names an element that only one side has, or a key with two values.
  template <typename Expected>
  std::string unorderedDiff(const Expected &expected) const {
    constexpr bool keyed = requires { typename Expected::mapped_type; };
    const auto keyOf = [](const auto &item) -> const auto & {
      if constexpr (keyed)
        return item.first;
      else
        return item;
    };
    const auto print = [](const auto &item) {
      return detail::truncateValue(detail::toStringSafe(item), 200);
    };

    for (const auto &item : expected) {
      const auto &key = keyOf(item);
      const auto found = this->Value.find(key);
      if (found == this->Value.end())
        return "missing element: " + print(item);
      if constexpr (keyed) {
        if (this->Value.count(key) == 1 && expected.count(key) == 1 &&
            !(*found == item))
          return "mismatch at key " + print(key) + ": got " + print(*found) +
                 ", expected " + print(item);
      }
    }
    for (const auto &item : this->Value)
      if (expected.find(keyOf(item)) == expected.end())
        return "unexpected element: " + print(item);

    if (this->Value.size() != expected.size())
      return "size mismatch: got " + std::to_string(this->Value.size()) +
             ", expected " + std::to_string(expected.size());
    return std::string();
  }

  template <typename Expected>
  std::string containerDiff(const Expected &expected) const {
    constexpr bool keyed = requires { typename Actual::mapped_type; };

    auto itA = this->Value.begin();
    auto itE = expected.begin();
    std::size_t i = 0;

    for (; itA != this->Value.end() && itE != expected.end();
         ++itA, ++itE, ++i) {
      if (!(*itA == *itE)) {
        std::string where = "index " + std::to_string(i);
        if constexpr (keyed) {
          if (itA->first == itE->first)
            where += ", key " + detail::toStringSafe(itA->first);
        }
        return "first mismatch at " + where + ": got " +
               detail::truncateValue(detail::toStringSafe(*itA), 200) +
               ", expected " +
               detail::truncateValue(detail::toStringSafe(*itE), 200);
      }
    }

    if (this->Value.size() != expected.size()) {
      return "size mismatch: got " + std::to_string(this->Value.size()) +
             ", expected " + std::to_string(expected.size());
    }

    return std::string();
  }
};

namespace detail {

/// How the callable of a death expectation (toAbort, toExit, ...) ended in
/// its child process.
struct DeathResult {
  bool Skipped = false;  ///< Windows child: another expectation's turn.
  bool Returned = false; ///< It returned without exiting.
  bool Threw = false;    ///< It threw (the message is in Detail).
  bool Aborted = false;  ///< abort(): SIGABRT, or the Windows CRT's abort.
  bool Crashed = false;  ///< Another signal, or a Windows exception.
  bool Exited = false;   ///< exit(ExitCode) or equivalent.
  int ExitCode = 0;      ///< When Exited.
  std::string Detail;    ///< The exception, the crash, or why it did not run.
  std::string Output;    ///< What the child printed, stdout and stderr.
};

/// Run `callable` in a child process (fork on POSIX; on Windows, the test
/// binary again, running only this expectation). Defined after Runner.
/// @param callable The code expected to end the process.
/// @return How it ended.
DeathResult runDeathTest(const Void &callable);

/// @brief How a death expectation's child ended, for failure messages.
/// @param result From runDeathTest().
/// @return "aborted", "exited with code 2", ..., and the child's output.
std::string describeDeath(const DeathResult &result);

} // namespace detail

/**
 * @brief The matchers of `expect([&] { ... })`: exceptions, and death tests
 * (abort, exit). Returned by expect(Void).
 */
class ThrowingExpectation : public AbsExpectation<Void, ThrowingExpectation> {
public:
  /// Passes when the callable aborts (`std::abort`, a failed `assert`,
  /// `std::terminate`). It runs in a child process; see README, "Death
  /// tests".
  void toAbort() const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Aborted, "toAbort()", result);
  }

  /// Passes when the callable ends the process with exit code `code`
  /// (`std::exit`, `std::quick_exit`, `_exit`). It runs in a child process.
  /// @param code The expected exit code.
  void toExit(int code) const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Exited && result.ExitCode == code,
                 "toExit(" + std::to_string(code) + ")", result);
  }

  /// toExit(code), and the child's output (stderr and stdout) contains
  /// `text`.
  /// @param code The expected exit code.
  /// @param text Text the output should contain.
  void toExitWithOutput(int code, const std::string &text) const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Exited && result.ExitCode == code &&
                     result.Output.find(text) != std::string::npos,
                 "toExitWithOutput(" + std::to_string(code) + ", " +
                     detail::toStringSafe(text) + ")",
                 result);
  }

  /// @brief An expectation on a callable.
  /// @param value The code to run.
  /// @param negated True after `.Not()`.
  ThrowingExpectation(Void value, bool negated = false)
      : AbsExpectation<Void, ThrowingExpectation>(std::move(value), negated) {}

  /// @brief Passes when the callable throws anything.
  void toThrow() const {
    bool threw = false;
    try {
      this->Value();
    } catch (...) {
      threw = true;
    }
    if (threw == this->Negated) {
      std::ostringstream os;
      os << "expect(Value)" << (this->Negated ? ".not." : ".") << "toThrow()";
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

  /// @brief Passes when the callable throws an `E`, or a type derived from
  /// it.
  /// @tparam E The expected exception type.
  template <typename E> void toThrowType() const {
    bool ok = false;
    try {
      this->Value();
    } catch (const E &) {
      ok = true;
    } catch (...) {
    }
    if (ok == this->Negated) {
      std::ostringstream os;
      os << "expect(Value)" << (this->Negated ? ".not." : ".")
         << "toThrowType<E>()";
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

  /// @brief Passes when the callable throws a std::exception whose what()
  /// is `expected`.
  /// @param expected The whole message.
  void toThrowMessage(const std::string &expected) const {
    bool ok = false;
    std::string message = "";
    try {
      this->Value();
    } catch (const std::exception &e) {
      message = e.what();
      if (e.what() == expected)
        ok = true;
    }
    if (ok == this->Negated) {
      std::ostringstream os;
      os << "expect to " << (this->Negated ? "not " : "") << "throw "
         << expected << " but received " << message;
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

private:
  void checkDeath(bool ok, const std::string &matcher,
                  const detail::DeathResult &result) const {
    if (ok == this->Negated)
      this->raise(AssertionError(
          "expect(Value)" + std::string(this->Negated ? ".not." : ".") +
              matcher + "\n  " + detail::describeDeath(result),
          this->Where));
  }
};

namespace detail {

/// Priority tag: `Rank<N>` converts to every `Rank<M>` with M < N, and the
/// closest one is the better conversion. Each CEST_MATCHER registered for a
/// type takes the next rank, so the matcher defined last for a type (which
/// inherits the ones before it) is always the one expect() returns.
template <int N>
struct Rank
#ifndef DOXYGEN_RUNNING // Doxygen takes the base for a recursion.
    : Rank<N - 1>
#endif
{
};
/// @brief The lowest rank: the generic expectation.
template <> struct Rank<0> {};

/// How many CEST_MATCHERs can be stacked on one type.
inline constexpr int MaxMatcherRank = 64;

/// Generic expectation, for any type. An lvalue of the expected type is
/// referred to; anything else (an rvalue, a string literal decaying to
/// `const char *`) is stored. See StoredValue.
/// @param value The value given to expect().
/// @return Its expectation.
template <typename T>
Expectation<std::decay_t<T>> expectImpl(T &&value, Rank<0>) {
  using A = std::decay_t<T>;
  if constexpr (std::is_lvalue_reference_v<T> &&
                std::is_same_v<std::remove_cvref_t<T>, A>) {
    return Expectation<A>(static_cast<const A &>(value));
  } else {
    return Expectation<A>(A(std::forward<T>(value)));
  }
}

} // namespace detail

/// @brief Starts an expectation: `expect(value).toBe(42);`.
///
/// The value is taken by reference, never copied when it is an lvalue: see
/// detail::StoredValue. The expectation must not outlive the expression it is
/// used in (`expect(x).toBe(y);`).
///
/// `where` is reported with a failure (`at <file>:<line>`). Leave it out: it
/// defaults to the line of the `expect()` call. A helper that checks values
/// for its caller can take a `std::source_location` parameter defaulted the
/// same way and pass it on, so failures point at the caller.
///
/// @param value The value to check.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its matchers: an Expectation, or the CEST_MATCHER class
///         registered for its type.
template <typename T>
decltype(auto)
expect(T &&value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  auto expectation = expectImpl(std::forward<T>(value),
                                detail::Rank<detail::MaxMatcherRank>{});
  expectation.setLocation(where);
  return expectation;
}

/// @brief Starts an expectation on code: `expect([&] { f(); }).toThrow();`.
/// @param value The code to run.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its matchers.
inline ThrowingExpectation
expect(Void value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  ThrowingExpectation expectation(std::move(value));
  expectation.setLocation(where);
  return expectation;
}

/// Like expect(), but a failure does not stop the test: it is recorded,
/// the test goes on, and fails at its end with every recorded failure.
/// See README, "Soft assertions".
/// @param value The value to check.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its soft matchers.
template <typename T>
decltype(auto)
softExpect(T &&value,
           detail::SourceLocation where = detail::SourceLocation::current()) {
  auto expectation = expect(std::forward<T>(value), where);
  expectation.setSoft(true);
  return expectation;
}

/// @brief Like expect(Void), soft (see softExpect()).
/// @param value The code to run.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its soft matchers.
inline ThrowingExpectation
softExpect(Void value,
           detail::SourceLocation where = detail::SourceLocation::current()) {
  ThrowingExpectation expectation = expect(std::move(value), where);
  expectation.setSoft(true);
  return expectation;
}

/// Run `block` with every expectation in it soft, including those of the
/// helpers it calls (on this thread).
/// @param block The code whose expectations are soft.
inline void soft(const Void &block) {
  struct Scope {
    Scope() { ++detail::softState().Depth; }
    ~Scope() { --detail::softState().Depth; }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
  } scope;
  block();
}

} // namespace cest

#endif // CEST_CORE_EXPECT_HPP
