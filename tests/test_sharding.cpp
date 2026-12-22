// --shard parsing and the shard a test path belongs to. The end-to-end
// checks (shards are disjoint, their union is the full run, environment
// variables) are in CheckShards.cmake.
#include "cest/core.hpp"

#include <algorithm>
#include <initializer_list>
#include <set>
#include <string>
#include <vector>

namespace {

cest::cli::Options parseArgs(std::initializer_list<const char *> args) {
  std::vector<const char *> argv(args.size() + 1);
  argv[0] = "cest";
  std::copy(args.begin(), args.end(), argv.begin() + 1);
  return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST_SUITE("sharding") {
  cest::describe("--shard", []() {
    cest::it("reads <index>/<total>", []() {
      const auto opts = parseArgs({"--shard=2/4"});
      cest::expect(opts.Error).toBe(std::string());
      cest::expect(opts.ShardIndex).toBe(std::uint64_t(2));
      cest::expect(opts.ShardTotal).toBe(std::uint64_t(4));
    });

    cest::it("is off by default", []() {
      cest::expect(parseArgs({}).ShardTotal).toBe(std::uint64_t(0));
    });

    cest::it("accepts the only shard of one", []() {
      cest::expect(parseArgs({"--shard=1/1"}).Error).toBe(std::string());
    });

    cest::it("rejects invalid values", []() {
      for (const char *bad :
           {"--shard=0/4", "--shard=5/4", "--shard=1/0", "--shard=4",
            "--shard=a/4", "--shard=1/b", "--shard=-1/4", "--shard=/4",
            "--shard=1/", "--shard="}) {
        cest::expect(parseArgs({bad}).Error.find("'--shard' expects") !=
                     std::string::npos)
            .toBe(true);
      }
    });
  });

  cest::describe("Runner::shardOf", []() {
    cest::it("hashes the path with FNV-1a", []() {
      // FNV-1a 64 of "" is its offset basis, ...037, and of "a" is
      // 0xaf63dc4c8601ec8c.
      cest::expect(cest::Runner::shardOf("", 4)).toBe(std::uint64_t(2));
      cest::expect(cest::Runner::shardOf("a", 4)).toBe(std::uint64_t(1));
      cest::expect(cest::Runner::shardOf("a", 1)).toBe(std::uint64_t(1));
    });

    cest::it("gives a shard between 1 and total", []() {
      std::set<std::uint64_t> seen;
      for (int i = 0; i < 200; ++i) {
        const auto shard =
            cest::Runner::shardOf("suite.test " + std::to_string(i), 5);
        cest::expect(shard >= 1 && shard <= 5).toBe(true);
        seen.insert(shard);
      }
      cest::expect(seen.size()).toBe(std::size_t(5));
    });

    cest::it("does not depend on the other tests", []() {
      cest::expect(cest::Runner::shardOf("db.connects", 3))
          .toBe(cest::Runner::shardOf("db.connects", 3));
    });
  });
}
