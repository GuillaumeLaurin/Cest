#ifndef CEST_UTILS_TEST_PATH_HPP
#define CEST_UTILS_TEST_PATH_HPP

#include <string>

namespace cest {

namespace utils {

/**
 * @brief Join a suite path and a name with a dot.
 *
 * The full path of a test is its enclosing `describe` names followed by the
 * test name, joined with dots: "lifecycle hooks.nested suite.wraps outer
 * hooks". The same form is used by --filter, by the JUnit reporter and by
 * the failure cache. The file a TEST_SUITE lives in is not part of the path.
 * An empty `prefix` or `name` is ignored.
 */
inline std::string joinTestPath(const std::string &prefix,
                                const std::string &name) {
  if (prefix.empty())
    return name;
  if (name.empty())
    return prefix;
  return prefix + "." + name;
}

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_TEST_PATH_HPP
