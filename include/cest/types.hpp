#ifndef CEST_TYPES_HPP
#define CEST_TYPES_HPP

#include <functional>
#include <regex>
#include <string>

/**
 * @file cest/types.hpp
 * @brief Small types shared by the whole framework.
 */

/**
 * @namespace cest
 * @brief Everything Cest offers: describe(), it(), expect(), the hooks, the
 * reporters and the mocks.
 */
namespace cest {

/// @brief A test body or a hook: a callable with no argument and no result.
using Void = std::function<void()>;

/**
 * @brief A regular expression that remembers its source, for messages.
 *
 * Built implicitly from a string, so `expect(s).toMatch("^a+$")` works.
 */
typedef struct Regex {
  /**
   * @brief Compiles `pattern` with the default ECMAScript grammar.
   * @param pattern The regular expression.
   * @throws std::regex_error If `pattern` is not a valid expression.
   */
  Regex(const std::string &pattern) : Pattern(pattern), Reg(pattern) {}

  /// @brief The expression as written, shown in failure messages.
  std::string Pattern;
  /// @brief The compiled expression.
  std::regex Reg;
} regex_t;

} // namespace cest

#endif // CEST_TYPES_HPP