#include "cest/core.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <set>
#include <string>
#include <vector>

namespace {

std::vector<int> shuffled(std::uint64_t seed, int count = 10) {
  std::vector<int> items(static_cast<std::size_t>(count));
  std::iota(items.begin(), items.end(), 0);
  cest::utils::Shuffler(seed).shuffle(items);
  return items;
}

/// A directory that is removed when the test is done.
struct TempDir {
  std::filesystem::path Path;

  TempDir() {
    static int counter = 0;
    Path = std::filesystem::temp_directory_path() /
           ("cest_test_" + std::to_string(++counter) + "_" +
            std::to_string(static_cast<long long>(
                std::chrono::steady_clock::now().time_since_epoch().count())));
    std::filesystem::create_directories(Path);
  }

  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(Path, ec);
  }

  std::string str() const { return Path.string(); }
};

cest::cli::Options parseArgs(const std::vector<std::string> &args) {
  std::vector<const char *> argv{"cest"};
  for (const auto &a : args)
    argv.push_back(a.c_str());
  return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST_SUITE("Shuffler") {
  cest::describe("determinism", []() {
    cest::it("gives the same order for the same seed",
             []() { cest::expect(shuffled(1234)).toEqual(shuffled(1234)); });

    cest::it("gives a different order for a different seed",
             []() { cest::expect(shuffled(1)).Not().toEqual(shuffled(2)); });

    cest::it("is identical on every platform (known answers)", []() {
      // Fisher-Yates driven by std::mt19937_64, whose sequence the standard
      // fixes. If this fails on one platform, seeds are no longer portable.
      cest::expect(shuffled(42))
          .toEqual(std::vector<int>{1, 7, 9, 0, 3, 8, 4, 2, 5, 6});
      cest::expect(shuffled(7))
          .toEqual(std::vector<int>{0, 7, 4, 9, 3, 1, 2, 8, 6, 5});
    });
  });

  cest::describe("correctness", []() {
    cest::it("keeps every element exactly once", []() {
      auto items = shuffled(99, 50);
      std::sort(items.begin(), items.end());
      std::vector<int> expected(50);
      std::iota(expected.begin(), expected.end(), 0);
      cest::expect(items).toEqual(expected);
    });

    cest::it("actually moves things", []() {
      std::vector<int> identity(20);
      std::iota(identity.begin(), identity.end(), 0);
      cest::expect(shuffled(5, 20)).Not().toEqual(identity);
    });

    cest::it("handles empty and single-element lists", []() {
      cest::expect(shuffled(1, 0).size()).toBe(std::size_t{0});
      cest::expect(shuffled(1, 1)).toEqual(std::vector<int>{0});
    });
  });
}

TEST_SUITE("orderItems (failed first + shuffle)") {
  cest::describe("without a shuffler", []() {
    cest::it("moves priority items first and keeps the original order", []() {
      std::vector<int> items{1, 2, 3, 4, 5, 6};
      cest::utils::orderItems(items, [](int n) { return n % 3 == 0; }, nullptr);
      cest::expect(items).toEqual(std::vector<int>{3, 6, 1, 2, 4, 5});
    });

    cest::it("does nothing when nothing has priority", []() {
      std::vector<int> items{3, 1, 2};
      cest::utils::orderItems(items, [](int) { return false; }, nullptr);
      cest::expect(items).toEqual(std::vector<int>{3, 1, 2});
    });
  });

  cest::describe("with a shuffler", []() {
    cest::it("keeps priority items first and in order, shuffles the rest",
             []() {
               std::vector<int> items(20);
               std::iota(items.begin(), items.end(), 0);
               cest::utils::Shuffler shuffler(3);
               cest::utils::orderItems(
                   items, [](int n) { return n == 17 || n == 4; }, &shuffler);

               cest::expect(items[0]).toBe(4);
               cest::expect(items[1]).toBe(17);

               std::vector<int> rest(items.begin() + 2, items.end());
               std::vector<int> original;
               for (int n = 0; n < 20; ++n) {
                 if (n != 4 && n != 17)
                   original.push_back(n);
               }
               cest::expect(rest).Not().toEqual(original);
               std::sort(rest.begin(), rest.end());
               cest::expect(rest).toEqual(original);
             });
  });
}

TEST_SUITE("FailureCache") {
  cest::describe("merge", []() {
    using cest::utils::FailureCache;

    cest::it("keeps failures of tests that did not run this time", []() {
      const auto merged = FailureCache::merge(
          {"a.one", "b.two"}, std::set<std::string>{"a.one"}, {});
      cest::expect(merged).toEqual(std::vector<std::string>{"b.two"});
    });

    cest::it("forgets a test that ran and passed", []() {
      const auto merged =
          FailureCache::merge({"a.one"}, std::set<std::string>{"a.one"}, {});
      cest::expect(merged.empty()).toBeTruthy();
    });

    cest::it("adds this run's failures, without duplicates", []() {
      const auto merged = FailureCache::merge(
          {"a.one"}, std::set<std::string>{"a.one", "c.three"},
          {"a.one", "c.three", "c.three"});
      cest::expect(merged).toEqual(
          std::vector<std::string>{"a.one", "c.three"});
    });

    cest::it("is empty after an all-passing full run", []() {
      const auto merged = FailureCache::merge(
          {"a.one", "b.two"}, std::set<std::string>{"a.one", "b.two", "c"}, {});
      cest::expect(merged.empty()).toBeTruthy();
    });
  });

  cest::describe("files", []() {
    using cest::utils::FailureCache;

    cest::it("round-trips a list of failures", []() {
      TempDir dir;
      FailureCache cache(dir.str() + "/cache");
      std::string error;
      cest::expect(cache.save({"one.two", "with space.three"}, error))
          .toBeTruthy();

      std::string warning;
      cest::expect(cache.load(warning))
          .toEqual(std::vector<std::string>{"one.two", "with space.three"});
      cest::expect(warning.empty()).toBeTruthy();
    });

    cest::it("writes an empty file when nothing failed", []() {
      TempDir dir;
      FailureCache cache(dir.str());
      std::string error;
      cest::expect(cache.save({}, error)).toBeTruthy();
      cest::expect(std::filesystem::exists(cache.file())).toBeTruthy();

      std::string warning;
      cest::expect(cache.load(warning).empty()).toBeTruthy();
    });

    cest::it("treats a missing cache as empty, without a warning", []() {
      TempDir dir;
      std::string warning;
      cest::expect(FailureCache(dir.str() + "/nope").load(warning).empty())
          .toBeTruthy();
      cest::expect(warning.empty()).toBeTruthy();
    });

    cest::it("accepts Windows line endings and blank lines", []() {
      TempDir dir;
      {
        std::ofstream out(dir.Path / FailureCache::FileName, std::ios::binary);
        out << "a.one\r\n\r\nb.two\r\n";
      }
      std::string warning;
      cest::expect(FailureCache(dir.str()).load(warning))
          .toEqual(std::vector<std::string>{"a.one", "b.two"});
    });

    cest::it("warns about and ignores a corrupt cache", []() {
      TempDir dir;
      {
        std::ofstream out(dir.Path / FailureCache::FileName, std::ios::binary);
        out << "a.one" << '\0' << "garbage\n";
      }
      std::string warning;
      cest::expect(FailureCache(dir.str()).load(warning).empty()).toBeTruthy();
      cest::expect(warning.empty()).toBeFalsy();
    });

    cest::it("reports a cache that cannot be written", []() {
      TempDir dir;
      // A regular file where the cache directory should be.
      {
        std::ofstream(dir.Path / "blocked") << "x";
      }
      std::string error;
      cest::expect(FailureCache(dir.str() + "/blocked").save({"a"}, error))
          .toBeFalsy();
      cest::expect(error.empty()).toBeFalsy();
    });
  });
}

TEST_SUITE("Command line: ordering options") {
  cest::describe("defaults", []() {
    cest::it("randomizes and uses .cest-cache without reordering", []() {
      const auto o = parseArgs({});
      cest::expect(o.Randomize).toBeTruthy();
      cest::expect(o.HasSeed).toBeFalsy();
      cest::expect(o.FailedFirst).toBeFalsy();
      cest::expect(o.NoCache).toBeFalsy();
      cest::expect(o.CachePath).toBe(std::string(".cest-cache"));
    });
  });

  cest::describe("--seed and --no-random", []() {
    cest::it("parses a seed", []() {
      const auto o = parseArgs({"--seed=12345"});
      cest::expect(o.HasSeed).toBeTruthy();
      cest::expect(o.Seed).toBe(std::uint64_t{12345});
    });

    cest::it("accepts a seed of 0", []() {
      cest::expect(parseArgs({"--seed=0"}).HasSeed).toBeTruthy();
    });

    cest::it("turns randomization off", []() {
      cest::expect(parseArgs({"--no-random"}).Randomize).toBeFalsy();
    });

    cest::it("rejects a bad seed", []() {
      cest::expect(parseArgs({"--seed=abc"}).Error.empty()).toBeFalsy();
      cest::expect(parseArgs({"--seed=-1"}).Error.empty()).toBeFalsy();
      cest::expect(parseArgs({"--seed"}).Error.empty()).toBeFalsy();
    });

    cest::it("rejects --seed together with --no-random", []() {
      cest::expect(parseArgs({"--seed=1", "--no-random"}).Error.empty())
          .toBeFalsy();
    });
  });

  cest::describe("failure cache options", []() {
    cest::it("--failed-first and -ff", []() {
      cest::expect(parseArgs({"--failed-first"}).FailedFirst).toBeTruthy();
      cest::expect(parseArgs({"-ff"}).FailedFirst).toBeTruthy();
    });

    cest::it("--failed-first-only implies --failed-first", []() {
      const auto o = parseArgs({"--failed-first-only"});
      cest::expect(o.FailedFirst).toBeTruthy();
      cest::expect(o.FailedFirstOnly).toBeTruthy();
    });

    cest::it("--cache-path takes a directory", []() {
      cest::expect(parseArgs({"--cache-path", "out/cache"}).CachePath)
          .toBe(std::string("out/cache"));
      cest::expect(parseArgs({"--cache-path=x"}).CachePath)
          .toBe(std::string("x"));
    });

    cest::it("--no-cache conflicts with --failed-first", []() {
      cest::expect(parseArgs({"--no-cache"}).Error.empty()).toBeTruthy();
      cest::expect(parseArgs({"--no-cache", "-ff"}).Error.empty()).toBeFalsy();
    });
  });
}
