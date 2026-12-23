// The snapshot file format and summary; the end-to-end behaviour of
// toMatchSnapshot is checked by CheckSnapshots.cmake.
#include "cest/core.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

cest::cli::Options parseSnapshotArgs(std::initializer_list<const char *> args) {
  std::vector<char *> argv{const_cast<char *>("cest_tests")};
  for (const char *arg : args)
    argv.push_back(const_cast<char *>(arg));
  return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
}

cest::utils::SnapshotEntries roundTrip(const cest::utils::SnapshotEntries &in) {
  cest::utils::SnapshotEntries out;
  std::string error;
  if (!cest::utils::parseSnapshots(cest::utils::formatSnapshots(in), out,
                                   error))
    throw std::runtime_error(error);
  return out;
}

bool parses(const std::string &text, std::string &error) {
  cest::utils::SnapshotEntries entries;
  return cest::utils::parseSnapshots(text, entries, error);
}

} // namespace

TEST_SUITE("snapshots") {
  cest::describe("snapshot files", []() {
    cest::it("keep values exactly", []() {
      const cest::utils::SnapshotEntries entries{
          {{"a.b", "1"}, "one line"},
          {{"a.b", "2"}, ""},
          {{"a.b", "named"}, "two\nlines"},
          {{"a.c", "1"}, "\nblank lines\n\n"},
          {{"a.c", "2"}, "| looks like a value line"},
      };
      cest::expect(roundTrip(entries) == entries).toBe(true);
    });

    cest::it("are sorted, with LF line ends", []() {
      const cest::utils::SnapshotEntries entries{{{"z", "1"}, "last"},
                                                 {{"a", "1"}, "first"}};
      const std::string text = cest::utils::formatSnapshots(entries);
      cest::expect(text.find('\r')).toBe(std::string::npos);
      cest::expect(text.find("test: a") < text.find("test: z")).toBe(true);
      cest::expect(text).toBe(std::string(cest::utils::SnapshotHeader) +
                              "\n\ntest: a\nname: 1\n| first\n"
                              "\ntest: z\nname: 1\n| last\n");
    });

    cest::it("are read with CRLF line ends too", []() {
      cest::utils::SnapshotEntries entries;
      std::string error;
      cest::expect(cest::utils::parseSnapshots(
                       "# header\r\n\r\ntest: t\r\nname: 1\r\n| a\r\n|\r\n",
                       entries, error))
          .toBe(true);
      cest::expect(entries.at({"t", "1"})).toBe(std::string("a\n"));
    });

    cest::it("report malformed text with its line", []() {
      std::string error;
      cest::expect(parses("| value first\n", error)).toBe(false);
      cest::expect(error).toBe(
          std::string("line 1: a value line outside a snapshot"));
      cest::expect(parses("test: t\nname: 1\n|x\n", error)).toBe(false);
      cest::expect(parses("test: t\nname: 1\n", error)).toBe(false);
      cest::expect(error).toBe(std::string("line 2: a snapshot has no value"));
      cest::expect(parses("test: t\ntest: u\nname: 1\n| v\n", error))
          .toBe(false);
      cest::expect(parses("garbage\n", error)).toBe(false);
      cest::expect(parses("", error)).toBe(true);
    });

    cest::it("report each other malformed layout", []() {
      std::string error;
      // A value line after 'test:' but before 'name:'.
      cest::expect(parses("test: t\n| v\n", error)).toBe(false);
      cest::expect(error).toBe(
          std::string("line 2: a value line outside a snapshot"));
      // 'name:' without 'test:', and inside a value.
      cest::expect(parses("name: 1\n", error)).toBe(false);
      cest::expect(error).toBe(
          std::string("line 1: 'name:' must follow 'test:'"));
      cest::expect(parses("test: t\nname: 1\n| v\nname: 2\n", error))
          .toBe(false);
      cest::expect(error).toBe(
          std::string("line 4: 'name:' must follow 'test:'"));
      // A comment ends a value; the next snapshot starts cleanly.
      cest::expect(
          parses("test: t\nname: 1\n| v\n# note\ntest: u\nname: 2\n| w\n",
                 error))
          .toBe(true);
    });

    cest::it("remove an emptied file and its empty directory", []() {
      const auto dir = std::filesystem::temp_directory_path() /
                       "cest_snapshot_edge" / "__snapshots__";
      const auto file = dir / "a.snap";
      std::string error;
      cest::expect(
          cest::utils::writeSnapshotFile(file, {{{"t", "1"}, "value"}}, error))
          .toBe(true);
      cest::expect(std::filesystem::exists(file)).toBe(true);
      cest::expect(cest::utils::writeSnapshotFile(file, {}, error)).toBe(true);
      cest::expect(std::filesystem::exists(file)).toBe(false);
      cest::expect(std::filesystem::exists(dir)).toBe(false);
      std::filesystem::remove_all(dir.parent_path());
    });

    cest::it("report a file that cannot be written", []() {
      const auto base =
          std::filesystem::temp_directory_path() / "cest_snapshot_blocked";
      std::filesystem::remove_all(base);
      {
        std::ofstream(base) << "a file, not a directory";
      }
      std::string error;
      cest::expect(cest::utils::writeSnapshotFile(
                       base / "a.snap", {{{"t", "1"}, "value"}}, error))
          .toBe(false);
      cest::expect(error.rfind("cannot write '", 0)).toBe(size_t(0));
      std::filesystem::remove_all(base);
    });

    cest::it("live in __snapshots__ next to the test file", []() {
      cest::expect(
          cest::utils::snapshotPathFor("src/tests/a_test.cpp").generic_string())
          .toBe(std::string("src/tests/__snapshots__/a_test.cpp.snap"));
      cest::expect(
          cest::utils::snapshotPathFor("src/tests/a_test.cpp", "out/snaps")
              .generic_string())
          .toBe(std::string("out/snaps/a_test.cpp.snap"));
    });
  });

  cest::describe("snapshot values", []() {
    cest::it("are the text of strings, the printed form of the rest", []() {
      cest::expect(cest::detail::snapshotText(std::string("a \"b\"\n")))
          .toBe(std::string("a \"b\"\n"));
      cest::expect(cest::detail::snapshotText("c-string"))
          .toBe(std::string("c-string"));
      cest::expect(cest::detail::snapshotText(42)).toBe(std::string("42"));
      cest::expect(cest::detail::snapshotText(std::vector<int>{1, 2}))
          .toBe(std::string("[1, 2]"));
    });

    cest::it("cannot be negated", []() {
      std::string message;
      try {
        cest::expect(1).Not().toMatchSnapshot();
      } catch (const cest::AssertionError &e) {
        message = e.what();
      }
      cest::expect(message).toBe(
          std::string("toMatchSnapshot() cannot be negated"));
    });
  });

  cest::describe("snapshot summary", []() {
    cest::it("lists the counts that are not zero", []() {
      cest::utils::SnapshotSummary summary;
      cest::expect(cest::utils::formatSnapshotSummary(summary))
          .toBe(std::string("0 total"));
      summary.Failed = 1;
      summary.Written = 2;
      summary.Passed = 3;
      summary.Obsolete = 1;
      cest::expect(cest::utils::formatSnapshotSummary(summary))
          .toBe(std::string("1 failed, 1 obsolete, 2 written, 3 passed, "
                            "6 total"));
    });
  });

  cest::describe("snapshot options", []() {
    cest::it("read -u, --ci and --snapshot-dir", []() {
      cest::expect(parseSnapshotArgs({"-u"}).UpdateSnapshots).toBe(true);
      cest::expect(parseSnapshotArgs({"--update-snapshots"}).UpdateSnapshots)
          .toBe(true);
      cest::expect(parseSnapshotArgs({"--ci"}).Ci).toBe(true);
      cest::expect(parseSnapshotArgs({"--snapshot-dir=snaps"}).SnapshotDir)
          .toBe(std::string("snaps"));
      cest::expect(parseSnapshotArgs({"--snapshot-dir="}).Error.empty())
          .toBe(false);
      const auto none = parseSnapshotArgs({});
      cest::expect(none.UpdateSnapshots || none.Ci).toBe(false);
    });
  });
}
