#ifndef CEST_UTILS_SNAPSHOT_HPP
#define CEST_UTILS_SNAPSHOT_HPP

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

/// A snapshot's key: the test path and the snapshot's name (its number in
/// the test, "1", "2"..., or the name given to toMatchSnapshot).
using SnapshotKey = std::pair<std::string, std::string>;

/// The snapshots of one file, sorted by key, so a file is written the same
/// way whatever the order the tests ran in.
using SnapshotEntries = std::map<SnapshotKey, std::string>;

/// What the snapshots of a run did, for the summary line.
struct SnapshotSummary {
  int Passed = 0;
  int Failed = 0;
  int Written = 0;  ///< New snapshots, written on their first run.
  int Updated = 0;  ///< Mismatches rewritten by --update-snapshots.
  int Obsolete = 0; ///< Unused snapshots, left in place.
  int Removed = 0;  ///< Unused snapshots removed by --update-snapshots.
  /// `<snapshot file>: <test path> (<name>)` of each obsolete snapshot.
  std::vector<std::string> ObsoleteNames;

  int total() const { return Passed + Failed + Written + Updated; }
};

/// "1 failed, 2 written, 3 passed, 6 total", the Snapshots: summary line.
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

inline constexpr const char *SnapshotHeader =
    "# Cest snapshots, v1. Update them with --update-snapshots (-u).";

/// `<dir>/__snapshots__/<file name>.snap` for the source file `<dir>/<file
/// name>`.
/// With `directory` (--snapshot-dir): `<directory>/<file name>.snap`.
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

/// Read the text formatSnapshots writes. CRLF line ends (a checkout with
/// autocrlf) are read as LF. False, with `error` set, if it is malformed.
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

/// Read a snapshot file. A file that does not exist has no snapshots.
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

/// Write a snapshot file, creating its directory. A file left without
/// snapshots is removed, and so is its directory if that is then empty.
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
