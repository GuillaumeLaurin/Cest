#ifndef CEST_UTILS_TEST_PATH_HPP
#define CEST_UTILS_TEST_PATH_HPP

/**
 * @file cest/utils/test_path.hpp
 * @brief The dotted path that names a test: "suite.nested.test".
 */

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
 *
 * @param prefix The path of the enclosing describes, or empty.
 * @param name The name to append, or empty.
 * @return `prefix.name`, or whichever of the two is not empty.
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
