#ifndef CEST_CORE_PRINTERS_HPP
#define CEST_CORE_PRINTERS_HPP

/**
 * @file cest/core/printers.hpp
 * @brief How values are turned into text, for failure messages, diffs, mock
 * call lists, `it.each` names and snapshots: cest::Printer and its fallbacks.
 */

#include "cest/type_traits.hpp"
#include "cest/utils/diff.hpp"
#include "cest/utils/type_name.hpp"

#include <concepts>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <version>

#if defined(__cpp_lib_format) && __cpp_lib_format >= 201907L
#include <format>
#define CEST_HAS_STD_FORMAT 1
#else
#define CEST_HAS_STD_FORMAT 0
#endif

/// @def CEST_HAS_STD_FORMAT
/// @brief 1 when `<format>` is available, else 0.

namespace cest {

/**
 * @brief Customisation point: how values of type `T` are printed in failure
 *        messages, diffs, mock call lists and `it.each` names.
 *
 * Specialise it, before the first expectation that prints a `T`, with a
 * static `print` that returns a string:
 *
 * @code
 * template <> struct cest::Printer<Order> {
 *   static std::string print(const Order &o) {
 *     return "Order#" + std::to_string(o.Id);
 *   }
 * };
 * @endcode
 *
 * The second parameter allows partial specialisations constrained with
 * std::enable_if_t. A specialisation wins over std::formatter and
 * operator<<.
 */
template <typename T, typename Enable = void> struct Printer {};

namespace detail {
/// @brief Whether T is a std::pair, as `value`.
template <typename T> struct is_pair : std::false_type {};
/// @brief Whether T is a std::pair: it is.
template <typename A, typename B>
struct is_pair<std::pair<A, B>> : std::true_type {};
/// @brief Whether T is a std::pair.
template <typename T> inline constexpr bool is_pair_v = is_pair<T>::value;

/// @brief Converts to std::string_view.
template <typename T>
concept StringLike = std::is_convertible_v<const T &, std::string_view>;

/// Whether `v` is a null `char *` / `const char *`. A char array (a string
/// literal) is never null, and is not compared with nullptr: GCC rejects that
/// comparison (-Wnonnull-compare).
/// @param v Any value.
/// @return True for a null C string.
template <typename T> bool isNullCString(const T &v) {
  if constexpr (std::is_same_v<std::remove_cv_t<T>, const char *> ||
                std::is_same_v<std::remove_cv_t<T>, char *>) {
    return v == nullptr;
  } else {
    return false;
  }
}

/// `cest::Printer<T>` has been specialised with a usable `print`.
template <typename T>
concept HasCestPrinter = requires(const T &v) {
  { ::cest::Printer<T>::print(v) } -> std::convertible_to<std::string>;
};

/// A class or enum that `std::format` can print. Built-in types keep Cest's
/// own formatting, so messages read the same with or without `<format>`.
#if CEST_HAS_STD_FORMAT
template <typename T>
concept HasStdFormatter =
    (std::is_class_v<T> || std::is_enum_v<T>) &&
    std::is_default_constructible_v<std::formatter<T, char>>;
#else
template <typename T>
concept HasStdFormatter = false;
#endif

/// Strings, printed in quotes in messages so that "1" and 1 differ.
template <typename T>
concept PrintedAsString = std::is_same_v<std::decay_t<T>, std::string> ||
                          std::is_same_v<std::decay_t<T>, std::string_view> ||
                          std::is_same_v<std::decay_t<T>, const char *> ||
                          std::is_same_v<std::decay_t<T>, char *>;

/// @brief `text` between double quotes, with `"`, backslash and control
/// characters escaped.
/// @param text Any text.
/// @return It quoted.
inline std::string quotedString(std::string_view text) {
  static const char Hex[] = "0123456789abcdef";
  std::string out = "\"";
  for (const char c : text) {
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\t':
      out += "\\t";
      break;
    case '\r':
      out += "\\r";
      break;
    default:
      if (static_cast<unsigned char>(c) < 0x20) {
        out += "\\x";
        out += Hex[static_cast<unsigned char>(c) >> 4];
        out += Hex[static_cast<unsigned char>(c) & 0xF];
      } else {
        out += c;
      }
    }
  }
  return out + "\"";
}

/// @brief Whether T is a std::optional, as `value`.
template <typename T> struct IsOptional : std::false_type {};
/// @brief Whether T is a std::optional: it is.
template <typename T> struct IsOptional<std::optional<T>> : std::true_type {};
/// @brief Whether T is a std::tuple, as `value`.
template <typename T> struct IsTuple : std::false_type {};
/// @brief Whether T is a std::tuple: it is.
template <typename... T> struct IsTuple<std::tuple<T...>> : std::true_type {};

/**
 * @brief How a value is printed in failure messages, diffs, mock call lists
 *        and `it.each` names.
 *
 * In order: a cest::Printer<T> specialisation; strings, quoted; a `char`,
 * in single quotes; `bool` as true / false; containers and pairs, element by
 * element with this same function; a class or enum with a std::formatter;
 * anything with operator<<; numbers; `<non-printable>` otherwise.
 *
 * @param v The value.
 * @return Its text.
 */
template <typename T> std::string toStringSafe(const T &v) {
  if (isNullCString(v))
    return "nullptr";
  if constexpr (HasCestPrinter<T>) {
    return std::string(::cest::Printer<T>::print(v));
  } else if constexpr (PrintedAsString<T>) {
    return quotedString(std::string_view(v));
  } else if constexpr (std::is_same_v<T, char>) {
    return std::string(1, '\'') + v + "'";
  } else if constexpr (std::is_same_v<T, bool>) {
    return v ? "true" : "false";
  } else if constexpr (is_container_v<T> && !std::is_same_v<T, std::string>) {
    std::string result = "[";
    auto iter = v.begin();
    while (iter != v.end()) {
      if (result.size() > MaxValueLength) {
        // Too long to read: say how many elements were left out.
        result += std::string(Ellipsis) + " (" +
                  std::to_string(std::distance(iter, v.end())) + " more";
        return result + ")]";
      }
      result += toStringSafe(*iter);
      if (++iter != v.end()) {
        result += ", ";
      }
    }
    return result + "]";
  } else if constexpr (is_pair_v<T>) {
    return "{" + toStringSafe(v.first) + ": " + toStringSafe(v.second) + "}";
  } else if constexpr (std::is_same_v<T, std::nullopt_t>) {
    return "nullopt";
  } else if constexpr (IsOptional<T>::value) {
    return v ? toStringSafe(*v) : std::string("nullopt");
  } else if constexpr (IsTuple<T>::value) {
    std::string result = "(";
    std::apply(
        [&result](const auto &...items) {
          [[maybe_unused]] bool first = true;
          ((result += (first ? "" : ", ") + toStringSafe(items), first = false),
           ...);
        },
        v);
    return result + ")";
  } else if constexpr (HasStdFormatter<T>) {
    return std::format("{}", v);
  } else if constexpr (is_streamable<T>::value) {
    std::ostringstream os;
    os << v;
    return os.str();
  } else if constexpr (std::is_arithmetic_v<T>) {
    return std::to_string(v);
  } else if constexpr (std::is_convertible_v<T, std::string>) {
    return quotedString(std::string(v));
  } else {
    return "<non-printable>";
  }
}

/// What a snapshot stores: the text itself for strings, the printed value
/// (see cest::Printer) for everything else.
/// @param value The value.
/// @return Its text.
template <typename T> std::string snapshotText(const T &value) {
  if constexpr (StringLike<T>) {
    if (isNullCString(value))
      return "nullptr";
    return std::string(std::string_view(value));
  } else {
    return toStringSafe(value);
  }
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_PRINTERS_HPP
