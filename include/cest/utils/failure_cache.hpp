#ifndef CEST_UTILS_FAILURE_CACHE_HPP
#define CEST_UTILS_FAILURE_CACHE_HPP

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <system_error>
#include <vector>

namespace cest {

namespace utils {

/**
 * @brief The list of tests that failed on the previous run.
 *
 * Stored as plain text, one test path per line, in
 * `<directory>/last-failures.txt` (default directory: `.cest-cache`):
 *
 *   expect().toBe compares equality
 *   lifecycle hooks.nested suite.wraps outer hooks
 *
 * See joinTestPath() for what a test path is.
 */
class FailureCache {
public:
  static constexpr const char *FileName = "last-failures.txt";

  explicit FailureCache(std::string directory)
      : Directory(std::move(directory)) {}

  std::filesystem::path file() const {
    return std::filesystem::path(Directory) / FileName;
  }

  /**
   * @brief Read the cached failures.
   *
   * A missing file is not an error (nothing failed, or this is the first
   * run). An unreadable or binary file is: `warning` is filled in and an
   * empty list is returned, so the caller can warn and carry on.
   */
  std::vector<std::string> load(std::string &warning) const {
    warning.clear();
    std::vector<std::string> paths;

    std::error_code ec;
    if (!std::filesystem::exists(file(), ec))
      return paths;

    if (!std::filesystem::is_regular_file(file(), ec)) {
      warning = file().string() + " is not a regular file";
      return {};
    }

    std::ifstream in(file(), std::ios::binary);
    if (!in) {
      warning = "cannot read " + file().string();
      return {};
    }

    std::string line;
    while (std::getline(in, line)) {
      if (!line.empty() && line.back() == '\r')
        line.pop_back();
      if (line.find('\0') != std::string::npos) {
        warning = file().string() + " is corrupt (binary data)";
        return {};
      }
      if (!line.empty())
        paths.push_back(line);
    }
    return paths;
  }

  /**
   * @brief Replace the cache with `failures`. An empty list leaves an empty
   *        file, which is what "all tests pass now" looks like.
   * @return false (and `error` set) if the file cannot be written.
   */
  bool save(const std::vector<std::string> &failures,
            std::string &error) const {
    error.clear();

    std::error_code ec;
    std::filesystem::create_directories(Directory, ec);

    std::ofstream out(file(), std::ios::binary | std::ios::trunc);
    if (!out) {
      error = "cannot write " + file().string();
      return false;
    }
    for (const auto &path : failures)
      out << path << "\n";
    return true;
  }

  /**
   * @brief What the cache should contain after a run.
   *
   * A run that only executed some of the tests (because of --filter or
   * `.only`) must not forget failures it did not look at: previous failures
   * are kept unless the test ran again, and this run's failures are added.
   *
   * @param previous  The cache before the run.
   * @param ran       Paths of every test that was executed (passed or failed).
   * @param failedNow Paths of the tests that failed in this run.
   */
  static std::vector<std::string>
  merge(const std::vector<std::string> &previous,
        const std::set<std::string> &ran,
        const std::vector<std::string> &failedNow) {
    std::vector<std::string> result;
    std::set<std::string> seen;

    auto add = [&](const std::string &path) {
      if (seen.insert(path).second)
        result.push_back(path);
    };

    for (const auto &path : previous) {
      if (ran.count(path) == 0)
        add(path);
    }
    for (const auto &path : failedNow)
      add(path);
    return result;
  }

private:
  std::string Directory;
};

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_FAILURE_CACHE_HPP
