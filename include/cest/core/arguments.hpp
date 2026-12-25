#ifndef CEST_CORE_ARGUMENTS_HPP
#define CEST_CORE_ARGUMENTS_HPP

/**
 * @file cest/core/arguments.hpp
 * @brief Lists of arguments, printed or passed to a callable: the rows of
 * `it.each`, the arguments of CEST_MATCHER_ARGS, the calls of a mock and the
 * counterexamples of forAll.
 */

#include "cest/core/printers.hpp"
#include "cest/utils/diff.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cest {

namespace detail {

/// @brief Whether an it.each row is a tuple or a pair, as `value`.
template <typename T> struct IsTupleRow : std::false_type {};
/// @brief Whether an it.each row is a tuple: it is.
template <typename... Ts>
struct IsTupleRow<std::tuple<Ts...>> : std::true_type {};
/// @brief Whether an it.each row is a pair: it is.
template <typename A, typename B>
struct IsTupleRow<std::pair<A, B>> : std::true_type {};

/// @brief Values printed with toStringSafe, separated by commas.
/// @param arguments The values.
/// @return E.g. `1, "a"`.
template <typename... Ts>
std::string joinArguments(const std::tuple<Ts...> &arguments) {
  std::string out;
  std::apply(
      [&out](const auto &...items) {
        [[maybe_unused]] bool first = true;
        ((out += (first ? "" : ", ") + toStringSafe(items), first = false),
         ...);
      },
      arguments);
  return out;
}

/// @brief The arguments of one call, printed with toStringSafe.
/// @param arguments The values.
/// @return E.g. `(1, "a")`.
template <typename... Ts>
std::string printArguments(const std::tuple<Ts...> &arguments) {
  return "(" + joinArguments(arguments) + ")";
}

/// The parameters of a function type, decayed, as a tuple:
/// `void(int low, int high)` gives `std::tuple<int, int>`. Used by
/// CEST_MATCHER_ARGS to store a matcher's arguments.
template <typename Signature> struct ParameterTuple;
/// @cond CEST_SPECIALIZATIONS
template <typename... Ps> struct ParameterTuple<void(Ps...)> {
  using type = std::tuple<std::decay_t<Ps>...>;
};
/// @endcond

/// @brief The calls a mock recorded, the first 10 of them in full.
/// @param calls The recorded arguments.
/// @return E.g. `[2 call(s): (1, "a"), (2, "b")]`.
template <typename Call>
std::string describeCallList(const std::vector<Call> &calls) {
  constexpr std::size_t Listed = 10;
  std::string out = "[" + std::to_string(calls.size()) + " call(s)";
  for (std::size_t i = 0; i < calls.size() && i < Listed; ++i)
    out += (i == 0 ? ": " : ", ") + printArguments(calls[i]);
  if (calls.size() > Listed)
    out += ", " + std::string(Ellipsis) + " (" +
           std::to_string(calls.size() - Listed) + " more)";
  return out + "]";
}

/// A value as it appears in an `it.each` name: like in failure messages,
/// except that a string or a char is written without quotes ("sqlite
/// backend", not "\"sqlite\" backend").
/// @param value The value.
/// @return Its text.
template <typename T> std::string namedValue(const T &value) {
  if constexpr (!HasCestPrinter<T> && PrintedAsString<T>) {
    return isNullCString(value) ? std::string("nullptr")
                                : std::string(std::string_view(value));
  } else if constexpr (!HasCestPrinter<T> && std::is_same_v<T, char>) {
    return std::string(1, value);
  } else {
    return ::cest::detail::toStringSafe(value);
  }
}

/// The elements of `row` as printed in names: `{0}`, `{1}`, ... A tuple or
/// pair gives one element per member; any other row is element `{0}`.
/// @param row The row.
/// @return Its printed elements.
template <typename Row> std::vector<std::string> printedRow(const Row &row) {
  if constexpr (IsTupleRow<Row>::value) {
    return std::apply(
        [](const auto &...items) {
          return std::vector<std::string>{namedValue(items)...};
        },
        row);
  } else {
    return {namedValue(row)};
  }
}

/// `pattern` with every `{N}` replaced by the Nth printed element of the
/// row. A `{N}` past the last element, or anything else in braces, is kept.
/// @param pattern The name pattern.
/// @param items From printedRow().
/// @return The test's name.
inline std::string formatRowName(const std::string &pattern,
                                 const std::vector<std::string> &items) {
  std::string out;
  std::size_t i = 0;
  while (i < pattern.size()) {
    if (pattern[i] == '{') {
      const std::size_t close = pattern.find('}', i + 1);
      if (close != std::string::npos && close > i + 1 && close - i <= 4) {
        const std::string digits = pattern.substr(i + 1, close - i - 1);
        if (std::all_of(digits.begin(), digits.end(),
                        [](char c) { return c >= '0' && c <= '9'; })) {
          const auto index = static_cast<std::size_t>(std::stoul(digits));
          if (index < items.size()) {
            out += items[index];
            i = close + 1;
            continue;
          }
        }
      }
    }
    out += pattern[i];
    ++i;
  }
  return out;
}

/// Whether `fn` can take the members of a tuple or pair row as parameters.
template <typename Fn, typename Row> struct AppliesTo : std::false_type {};
template <typename Fn, typename... Ts>
struct AppliesTo<Fn, std::tuple<Ts...>>
    : std::is_invocable<const Fn &, const Ts &...> {};
template <typename Fn, typename A, typename B>
struct AppliesTo<Fn, std::pair<A, B>>
    : std::is_invocable<const Fn &, const A &, const B &> {};

/// Call `fn` with the row: a tuple or pair is unpacked into the parameters
/// (std::apply) when `fn` takes them, otherwise the row is passed whole.
/// @param fn The test's body.
/// @param row The row.
template <typename Fn, typename Row>
void invokeRow(const Fn &fn, const Row &row) {
  if constexpr (AppliesTo<Fn, Row>::value) {
    std::apply(fn, row);
  } else {
    static_assert(std::is_invocable_v<const Fn &, const Row &>,
                  "the callable of it.each / describe.each must take the "
                  "row, or the members of a tuple row");
    fn(row);
  }
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_ARGUMENTS_HPP
