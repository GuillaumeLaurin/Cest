#ifndef CEST_CORE_INFO_HPP
#define CEST_CORE_INFO_HPP

/**
 * @file cest/core/info.hpp
 * @brief cest::Info: a message shown under any failure of its scope, and what
 * CEST_CAPTURE declares.
 */

#include "cest/core/failure.hpp"
#include "cest/core/printers.hpp"

#include <cstddef>
#include <exception>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cest {

namespace detail {

/// @brief Splits the text of CEST_CAPTURE's arguments at its top-level
/// commas.
/// @param text The arguments, as the preprocessor wrote them.
/// @return One trimmed name per argument.
inline std::vector<std::string> splitCaptureNames(std::string_view text) {
  std::vector<std::string> names;
  std::string current;
  int depth = 0;
  char quote = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (quote != 0) {
      current += c;
      if (c == '\\' && i + 1 < text.size())
        current += text[++i];
      else if (c == quote)
        quote = 0;
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(' || c == '[' || c == '{') {
      ++depth;
    } else if (c == ')' || c == ']' || c == '}') {
      --depth;
    } else if (c == ',' && depth == 0) {
      names.push_back(current);
      current.clear();
      continue;
    }
    current += c;
  }
  names.push_back(current);
  for (auto &name : names) {
    const auto first = name.find_first_not_of(" \t\n");
    const auto last = name.find_last_not_of(" \t\n");
    name = first == std::string::npos ? std::string()
                                      : name.substr(first, last - first + 1);
  }
  return names;
}

} // namespace detail

/**
 * @brief A message shown under any failure of its scope (GoogleTest's
 *        SCOPED_TRACE, Catch2's INFO): `cest::Info context("id = ", id);`.
 *
 * The arguments are joined: strings as they are, other values printed as
 * in failure messages (see cest::Printer). The message is kept from the
 * construction to the end of the scope, on the current thread.
 */
class Info {
public:
  /// @brief Opens the scope's message.
  /// @param args Joined into the message.
  template <typename... Args> explicit Info(const Args &...args) {
    std::string message;
    ((message += detail::snapshotText(args)), ...);
    push(std::move(message));
  }

  Info(const Info &) = delete;
  Info &operator=(const Info &) = delete;

  /// @brief Closes the scope's message.
  ~Info() {
    auto &state = detail::infoState();
    // Leaving because of an exception: keep the message for the report.
    if (std::uncaught_exceptions() > Exceptions)
      state.Unwound.insert(state.Unwound.begin(), state.Messages.back());
    state.Messages.pop_back();
  }

protected:
  /// @brief Selects the CEST_CAPTURE constructor.
  struct Captured {};

  /// @brief CEST_CAPTURE: "name := value" for each argument.
  /// @param names The arguments' text (see splitCaptureNames()).
  /// @param args Their values.
  template <typename... Args>
  Info(Captured, std::string_view names, const Args &...args) {
    const auto split = detail::splitCaptureNames(names);
    std::string message;
    std::size_t i = 0;
    const auto add = [&](const auto &value) {
      if (!message.empty())
        message += ", ";
      message += (i < split.size() ? split[i] : std::string("?")) +
                 " := " + detail::toStringSafe(value);
      ++i;
    };
    (add(args), ...);
    push(std::move(message));
  }

private:
  int Exceptions = std::uncaught_exceptions();

  static void push(std::string message) {
    detail::infoState().Messages.push_back(std::move(message));
  }
};

namespace detail {

/// @brief What CEST_CAPTURE declares.
class Capture : public Info {
public:
  /// @brief Opens the scope's message.
  /// @param names The arguments' text.
  /// @param args Their values.
  template <typename... Args>
  Capture(std::string_view names, const Args &...args)
      : Info(Captured{}, names, args...) {}
};

} // namespace detail

} // namespace cest

#endif // CEST_CORE_INFO_HPP
