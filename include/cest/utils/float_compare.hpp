#ifndef CEST_UTILS_FLOAT_COMPARE_HPP
#define CEST_UTILS_FLOAT_COMPARE_HPP

/**
 * @file include/cest/utils/float_compare.hpp
 *
 * Floating-point comparisons with an absolute, relative or ULP tolerance,
 * for toBeWithinAbsolute, toBeWithinRelative and toBeWithinUlps.
 */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>

namespace cest {

namespace detail {

/// `x` with enough digits to tell it from its neighbours.
template <typename T> std::string fullPrecision(T x) {
  std::ostringstream os;
  os.precision(std::numeric_limits<T>::max_digits10);
  os << x;
  return os.str();
}

/// a == b for values that are not NaN, without -Wfloat-equal.
template <typename T> bool sameValue(T a, T b) { return !(a < b) && !(b < a); }

inline std::uint64_t saturatingAdd(std::uint64_t a, std::uint64_t b) {
  return a > std::numeric_limits<std::uint64_t>::max() - b
             ? std::numeric_limits<std::uint64_t>::max()
             : a + b;
}

inline std::uint64_t saturatingMul(std::uint64_t a, std::uint64_t b) {
  return a != 0 && b > std::numeric_limits<std::uint64_t>::max() / a
             ? std::numeric_limits<std::uint64_t>::max()
             : a * b;
}

/// The binade of a finite `x >= 0`: [Bottom, Bottom * 2) with values
/// Spacing apart, numbered Index. The subnormals (and 0) form the binade
/// below the smallest normal one.
template <typename T> struct Binade {
  int Index;
  T Bottom;
  T Spacing;
};

template <typename T> Binade<T> binadeOf(T x) {
  constexpr int Digits = std::numeric_limits<T>::digits;
  constexpr int MinExp = std::numeric_limits<T>::min_exponent;
  if (x < std::numeric_limits<T>::min())
    return {MinExp - 1, T(0), std::ldexp(T(1), MinExp - Digits)};
  int e = 0;
  (void)std::frexp(x, &e); // x = f * 2^e, f in [0.5, 1).
  return {e, std::ldexp(T(1), e - 1), std::ldexp(T(1), e - Digits)};
}

/// How many representable values separate finite `a` and `b`, with
/// 0 <= a <= b. Every step is exact: it divides a difference within one
/// binade by that binade's spacing.
template <typename T> std::uint64_t ulpsBetweenPositive(T a, T b) {
  const Binade<T> low = binadeOf(a);
  const Binade<T> high = binadeOf(b);
  const auto steps = [](T from, T to, T spacing) {
    return static_cast<std::uint64_t>((to - from) / spacing);
  };
  if (low.Index == high.Index)
    return steps(a, b, low.Spacing);
  constexpr std::uint64_t PerBinade = std::uint64_t(1)
                                      << (std::numeric_limits<T>::digits - 1);
  // To the top of a's binade, through the full binades, then into b's.
  const T lowTop = low.Index == std::numeric_limits<T>::min_exponent - 1
                       ? std::numeric_limits<T>::min()
                       : low.Bottom * 2;
  std::uint64_t total = steps(a, lowTop, low.Spacing);
  total = saturatingAdd(total, saturatingMul(static_cast<std::uint64_t>(
                                                 high.Index - low.Index - 1),
                                             PerBinade));
  return saturatingAdd(total, steps(high.Bottom, b, high.Spacing));
}

/// The number of representable values between `a` and `b`: 0 when they
/// are equal (+0 and -0 too), saturated at the largest std::uint64_t.
/// Empty when one is NaN, or one is infinite and they differ.
template <typename T> std::optional<std::uint64_t> ulpDistance(T a, T b) {
  static_assert(std::is_floating_point_v<T>);
  if (std::isnan(a) || std::isnan(b))
    return std::nullopt;
  if (std::isinf(a) || std::isinf(b)) {
    if (sameValue(a, b))
      return std::uint64_t(0);
    return std::nullopt;
  }
  if (sameValue(a, b))
    return std::uint64_t(0);
  if (std::signbit(a) != std::signbit(b) && !sameValue(a, T(0)) &&
      !sameValue(b, T(0)))
    return saturatingAdd(ulpsBetweenPositive(T(0), std::abs(a)),
                         ulpsBetweenPositive(T(0), std::abs(b)));
  T x = std::abs(a), y = std::abs(b);
  if (x > y)
    std::swap(x, y);
  return ulpsBetweenPositive(x, y);
}

/// A floating-point type, or a range of one (std::vector<double>, ...).
template <typename T>
concept FloatOrFloatRange =
    std::is_floating_point_v<T> || requires(const T &range) {
      requires std::is_floating_point_v<
          std::remove_cvref_t<decltype(*std::begin(range))>>;
      std::end(range);
    };

/// The outcome of one comparison: whether it matched, and the distance
/// to show in a failure.
struct FloatComparison {
  bool Matches = false;
  std::string Distance;
};

/// Infinities match only themselves; NaN matches nothing.
template <typename T> std::optional<FloatComparison> special(T a, T b) {
  if (std::isnan(a) || std::isnan(b))
    return FloatComparison{false, "NaN is never within a tolerance"};
  if (std::isinf(a) || std::isinf(b))
    return FloatComparison{sameValue(a, b), sameValue(a, b)
                                                ? "none (equal infinities)"
                                                : "infinite"};
  return std::nullopt;
}

template <typename T>
FloatComparison withinAbsolute(T actual, T expected, T margin) {
  if (auto s = special(actual, expected))
    return *s;
  const T distance = std::abs(actual - expected);
  return {distance <= margin, fullPrecision(distance)};
}

/// |actual - expected| <= epsilon * max(|actual|, |expected|).
template <typename T>
FloatComparison withinRelative(T actual, T expected, T epsilon) {
  if (auto s = special(actual, expected))
    return *s;
  const T distance = std::abs(actual - expected);
  const T scale = std::max(std::abs(actual), std::abs(expected));
  const T relative = sameValue(scale, T(0)) ? T(0) : distance / scale;
  return {distance <= epsilon * scale, fullPrecision(relative) + " relative (" +
                                           fullPrecision(distance) +
                                           " absolute)"};
}

template <typename T>
FloatComparison withinUlps(T actual, T expected, std::uint64_t ulps) {
  if (auto s = special(actual, expected))
    return *s;
  const std::uint64_t distance = *ulpDistance(actual, expected);
  return {distance <= ulps, std::to_string(distance) + " ULP(s)"};
}

} // namespace detail

} // namespace cest

#endif // CEST_UTILS_FLOAT_COMPARE_HPP
