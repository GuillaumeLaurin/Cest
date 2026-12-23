#ifndef CEST_UTILS_SNAPSHOT_HPP
#define CEST_UTILS_SNAPSHOT_HPP

/**
 * @file cest/utils/snapshot.hpp
 * @brief Snapshot files: their format, reading and writing them.
 */

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace cest {

namespace utils {

/// @brief A snapshot's key: the test path and the snapshot's name (its number
/// in the test, "1", "2"..., or the name given to toMatchSnapshot).
using SnapshotKey = std::pair<std::string, std::string>;

/// @brief The snapshots of one file, sorted by key, so a file is written the
/// same way whatever the order the tests ran in.
using SnapshotEntries = std::map<SnapshotKey, std::string>;

/// @brief What the snapshots of a run did, for the summary line.
struct SnapshotSummary {
  int Passed = 0;   ///< Snapshots that matched.
  int Failed = 0;   ///< Snapshots that did not match.
  int Written = 0;  ///< New snapshots, written on their first run.
  int Updated = 0;  ///< Mismatches rewritten by --update-snapshots.
  int Obsolete = 0; ///< Unused snapshots, left in place.
  int Removed = 0;  ///< Unused snapshots removed by --update-snapshots.
  /// @brief `<snapshot file>: <test path> (<name>)` of each obsolete one.
  std::vector<std::string> ObsoleteNames;

  /// @brief The snapshots checked or written.
  /// @return Passed + Failed + Written + Updated.
  int total() const { return Passed + Failed + Written + Updated; }
};

/**
 * @brief The "Snapshots:" summary line.
 * @param s What the snapshots did.
 * @return E.g. "1 failed, 2 written, 3 passed, 6 total".
 */
inline std::string formatSnapshotSummary(const SnapshotSummary &s) {
  std::string out;
  const auto add = [&out](int count, const char *what) {
    if (count > 0)
      out += std::to_string(count) + " " + what + ", ";
  };
  add(s.Failed, "failed");
  add(s.Obsolete, "obsolete");
  add(s.Removed, "removed");
  add(s.Written, "written");
  add(s.Updated, "updated");
  add(s.Passed, "passed");
  return out + std::to_string(s.total()) + " total";
}

/// @brief The first line of every snapshot file.
inline constexpr const char *SnapshotHeader =
    "# Cest snapshots, v1. Update them with --update-snapshots (-u).";

/**
 * @brief Where the snapshots of a source file are stored.
 * @param sourceFile The test's source file, `<dir>/<file name>`.
 * @param directory The --snapshot-dir, or empty.
 * @return `<dir>/__snapshots__/<file name>.snap`, or
 *         `<directory>/<file name>.snap` when `directory` is given.
 */
inline std::filesystem::path
snapshotPathFor(const std::string &sourceFile,
                const std::string &directory = std::string()) {
  const std::filesystem::path source(sourceFile);
  const std::string name = source.filename().string() + ".snap";
  if (!directory.empty())
    return std::filesystem::path(directory) / name;
  return source.parent_path() / "__snapshots__" / name;
}

/**
 * @brief The text of a snapshot file:
 *
 *   # Cest snapshots, v1. Update them with --update-snapshots (-u).
 *
 *   test: invoice.renders the total
 *   name: 1
 *   | Total: 42
 *   |
 *
 * One block per snapshot, sorted by key, each value line after "| " (an
 * empty line is a lone "|"). Lines end with LF.
 *
 * @param entries The snapshots to write.
 * @return The file's text.
 */
inline std::string formatSnapshots(const SnapshotEntries &entries) {
  std::string out = std::string(SnapshotHeader) + "\n";
  for (const auto &[key, value] : entries) {
    out += "\ntest: " + key.first + "\nname: " + key.second + "\n";
    std::size_t start = 0;
    for (;;) {
      const std::size_t end = value.find('\n', start);
      const std::string line = value.substr(
          start, end == std::string::npos ? std::string::npos : end - start);
      out += line.empty() ? "|\n" : "| " + line + "\n";
      if (end == std::string::npos)
        break;
      start = end + 1;
    }
  }
  return out;
}

/**
 * @brief Reads the text formatSnapshots() writes. CRLF line ends (a
 * checkout with autocrlf) are read as LF.
 * @param text The file's text.
 * @param out Receives the snapshots.
 * @param error Set to "line N: why" when the text is malformed.
 * @return False, with `error` set, if the text is malformed.
 */
inline bool parseSnapshots(const std::string &text, SnapshotEntries &out,
                           std::string &error) {
  out.clear();
  std::istringstream in(text);
  std::string line;
  std::size_t number = 0;
  bool inValue = false;
  SnapshotKey key;
  std::string value;
  bool hasTest = false;
  const auto finish = [&]() {
    if (inValue)
      out[key] = value;
    inValue = false;
    hasTest = false;
    value.clear();
  };
  while (std::getline(in, line)) {
    ++number;
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    const auto bad = [&](const std::string &why) {
      error = "line " + std::to_string(number) + ": " + why;
      return false;
    };
    if (line.rfind("|", 0) == 0) {
      if (!inValue) {
        if (!hasTest || key.second.empty())
          return bad("a value line outside a snapshot");
        inValue = true;
      } else {
        value += "\n";
      }
      if (line.size() > 1) {
        if (line[1] != ' ')
          return bad("expected '| ' at the start of a value line");
        value += line.substr(2);
      }
    } else if (line.rfind("test: ", 0) == 0) {
      if (hasTest && !inValue)
        return bad("a snapshot has no value");
      finish();
      key = {line.substr(6), std::string()};
      hasTest = true;
    } else if (line.rfind("name: ", 0) == 0) {
      if (!hasTest || inValue)
        return bad("'name:' must follow 'test:'");
      key.second = line.substr(6);
    } else if (line.empty() || line[0] == '#') {
      finish();
    } else {
      return bad("unexpected line '" + line + "'");
    }
  }
  if (hasTest && !inValue) {
    error = "line " + std::to_string(number) + ": a snapshot has no value";
    return false;
  }
  finish();
  return true;
}

/**
 * @brief Reads a snapshot file. A file that does not exist has no snapshots.
 * @param path The snapshot file.
 * @param out Receives the snapshots.
 * @param error Set when the file cannot be read or is malformed.
 * @return False, with `error` set, on failure.
 */
inline bool readSnapshotFile(const std::filesystem::path &path,
                             SnapshotEntries &out, std::string &error) {
  out.clear();
  std::error_code ec;
  if (!std::filesystem::exists(path, ec))
    return true;
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "cannot read '" + path.string() + "'";
    return false;
  }
  std::ostringstream text;
  text << in.rdbuf();
  if (!parseSnapshots(text.str(), out, error)) {
    error = path.string() + ", " + error;
    return false;
  }
  return true;
}

/**
 * @brief Writes a snapshot file, creating its directory. A file left without
 * snapshots is removed, and so is its directory if that is then empty.
 * @param path The snapshot file.
 * @param entries Its snapshots.
 * @param error Set when the file cannot be written.
 * @return False, with `error` set, on failure.
 */
inline bool writeSnapshotFile(const std::filesystem::path &path,
                              const SnapshotEntries &entries,
                              std::string &error) {
  std::error_code ec;
  if (entries.empty()) {
    std::filesystem::remove(path, ec);
    if (std::filesystem::is_empty(path.parent_path(), ec))
      std::filesystem::remove(path.parent_path(), ec);
    return true;
  }
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    error = "cannot write '" + path.string() + "'";
    return false;
  }
  out << formatSnapshots(entries);
  if (!out) {
    error = "cannot write '" + path.string() + "'";
    return false;
  }
  return true;
}

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_SNAPSHOT_HPP
