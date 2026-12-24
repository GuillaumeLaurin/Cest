#ifndef CEST_CLI_HPP
#define CEST_CLI_HPP

/**
 * @file cest/cli.hpp
 * @brief The command line of a test executable: its options, their parsing
 * and the --help text.
 */

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "cest/utils/windows.hpp"

namespace cest {

/**
 * @namespace cest::cli
 * @brief The command line: Options, parse() and usage().
 */
namespace cli {

/// @brief One `--reporter=<kind>[:<path>]` occurrence.
struct ReporterSpec {
  std::string Kind; ///< "console", "junit", "github", "json" or "tap".
  std::string Path; ///< Output file (junit only). May be empty.
};

/// @brief What `--list-tests` prints.
enum class ListFormat {
  None, ///< Run the tests (no `--list-tests`).
  Text, ///< `--list-tests`: one full test path (and its tags) per line.
  Json, ///< `--list-tests=json`: path, file, skipped and focused per test.
};

/// @brief Result of parsing the command line: one field per option.
struct Options {
  std::vector<ReporterSpec> Reporters; ///< `--reporter`, repeatable.
  std::string Output;            ///< `--output=<file>` (junit default path).
  long long SlowThresholdMs = 0; ///< `--slow-threshold=<ms>`, 0 = disabled.
  std::string Filter;            ///< `--filter=<pattern>`, empty = no filter.
  std::string Exclude;           ///< `--exclude=<pattern>`, empty = none.
  std::vector<std::string> Tags; ///< `--tag=<tag>`, repeatable.
  std::vector<std::string> ExcludedTags; ///< `--exclude-tag=<tag>`.
  bool Regex = false;                 ///< `-e` / `--regex`: Filter is a regex.
  std::string Exact;                  ///< `--exact=<path>`, empty = not given.
  ListFormat List = ListFormat::None; ///< `--list-tests[=text|json]`.
  /// @brief `--shard=<index>/<total>`, or CEST_SHARD_INDEX: the shard to
  /// run. 0 / 0 = no sharding; otherwise 1 <= ShardIndex <= ShardTotal.
  std::uint64_t ShardIndex = 0;
  /// @brief `--shard=<index>/<total>`, or CEST_TOTAL_SHARDS: the number of
  /// shards.
  std::uint64_t ShardTotal = 0;
  bool SummaryOnly = false;     ///< `--summary-only`: one summary line.
  bool Randomize = true;        ///< Cleared by `--no-random`.
  bool HasSeed = false;         ///< `--seed=<N>` was given.
  std::uint64_t Seed = 0;       ///< Value of `--seed`.
  bool FailedFirst = false;     ///< `--failed-first` / `-ff`.
  bool FailedFirstOnly = false; ///< `--failed-first-only`.
  bool NoCache = false;         ///< `--no-cache`.
  bool Isolate = false;         ///< `--isolate`: one process per test.
  long long TimeoutMs = 0;      ///< `--timeout=<ms>`, 0 = none.
  long long Bail = 0;           ///< `--bail[=<n>]`: stop after n failed tests.
  long long Repeat = 1;         ///< `--repeat=<n>`: run the tests n times.
  long long Retries = 0;        ///< `--retries=<n>`: run a failing test again.
  long long Slowest = 0;       ///< `--slowest[=<n>]`: list the n slowest tests.
  long long PropertyCases = 0; ///< `--property-cases=<n>`, 0 = 100.
  bool DetectLeaks = false;    ///< `--detect-leaks` (CEST_LEAK_DETECTION).
  bool Benchmark = false;      ///< `--benchmark`: run the cest::bench.
  long long BenchmarkSamples = 0; ///< `--benchmark-samples=<n>`, 0 = 100.
  bool UpdateSnapshots = false;   ///< `-u` / `--update-snapshots`.
  bool Ci = false; ///< `--ci`: a missing snapshot fails, not written.
  /// @brief `--snapshot-dir=<dir>`: the snapshot files go there, not next to
  /// the test files.
  std::string SnapshotDir;
  /// @brief `-j N` / `--jobs=N`: worker processes; 0 = one per hardware thread.
  long long Jobs = 1;
  /// @brief `--cest-worker`: this process runs, for a `-j` parent, the tests
  /// whose paths it reads on stdin. Internal.
  bool Worker = false;
  /// @brief `--cest-isolated-child`: this process runs one test for an
  /// `--isolate` parent and reports to it on stdout. Internal.
  bool IsolatedChild = false;
  /// @brief `--cest-death-child=<n>`: on Windows, this process runs the n-th
  /// death expectation of the --exact test for its parent. Internal.
  long long DeathChild = 0;
  /// @brief `--cest-property-seed=<n>`: the cest::forAll seed of an --isolate
  /// child or a -j worker, the parent's (they run with --no-random).
  std::optional<std::uint64_t> PropertySeed;
  std::string CachePath = ".cest-cache"; ///< `--cache-path <dir>`.
  bool Help = false;                     ///< `-h` / `--help`.
  std::string Error; ///< Non-empty when the command line is invalid.
};

/// @brief The --help text.
/// @return Every option, with a line on what it does.
inline const char *usage() {
  return "Usage: <test-binary> [options]\n"
         "\n"
         "Options:\n"
         "  --reporter=<kind>[:<file>]  Add a reporter. Repeatable.\n"
         "                              kinds: console (default), junit,\n"
         "                              github, json, tap\n"
         "                              e.g. --reporter=console "
         "--reporter=junit:results.xml\n"
         "  --output=<file>             Output file for a junit reporter that\n"
         "                              has no explicit file "
         "(default: results.xml)\n"
         "  --slow-threshold=<ms>       Highlight tests slower than <ms> in "
         "the\n"
         "                              console reporter\n"
         "  --filter=<pattern>          Run only tests whose full path\n"
         "                              (describe.describe.it) contains "
         "<pattern>\n"
         "  --exclude=<pattern>         Leave out the tests whose full path "
         "contains <pattern>\n"
         "  -e, --regex                 Treat --filter and --exclude as "
         "regular expressions\n"
         "  --tag=<tag>                 Run only the tests with this tag "
         "(repeatable)\n"
         "  --exclude-tag=<tag>         Leave out the tests with this tag "
         "(repeatable)\n"
         "  --exact=<path>              Run only the test whose full path is\n"
         "                              exactly <path> (no pattern, no regex)\n"
         "  --list-tests[=text|json]    Print the tests that would run, one\n"
         "                              path per line with its tags (or\n"
         "                              JSON), and exit\n"
         "  --shard=<index>/<total>     Run only the tests of shard <index>\n"
         "                              (1-based) out of <total>. Same as\n"
         "                              CEST_SHARD_INDEX / CEST_TOTAL_SHARDS\n"
         "  --summary-only              Print one line: PASS n FAIL n SKIP n "
         "DURATION s\n"
         "  --seed=<N>                  Seed for the random order "
         "(printed on every run)\n"
         "  --no-random                 Run tests in registration order\n"
         "  -ff, --failed-first         Run tests that failed last time "
         "first\n"
         "  --failed-first-only         Run only the tests that failed last "
         "time\n"
         "  --cache-path <dir>          Where the failure cache lives "
         "(default: .cest-cache)\n"
         "  --no-cache                  Neither read nor write the failure "
         "cache\n"
         "  --timeout=<ms>              Fail a test that runs longer than "
         "<ms>\n"
         "                              (default for tests without their "
         "own)\n"
         "  --bail[=<n>]                Stop after <n> failed tests "
         "(default 1)\n"
         "  --slowest[=<n>]             List the <n> slowest tests after the "
         "summary\n"
         "                              (default 10)\n"
         "  --property-cases=<n>        Cases per cest::forAll call "
         "(default 100)\n"
         "  --benchmark                 Run the cest::bench measurements "
         "(skipped\n"
         "                              otherwise)\n"
         "  --benchmark-samples=<n>     Samples per benchmark (default 100;"
         " implies\n"
         "                              --benchmark)\n"
         "  --detect-leaks              Fail the tests that leak memory "
         "(needs\n"
         "                              CEST_LEAK_DETECTION)\n"
         "  --repeat=<n>                Run the tests <n> times\n"
         "  --retries=<n>               Run a failing test up to <n> more "
         "times\n"
         "  -u, --update-snapshots      Rewrite the snapshots that do not "
         "match,\n"
         "                              and remove the obsolete ones\n"
         "  --snapshot-dir=<dir>        Keep the snapshot files in <dir>\n"
         "  --ci                        Fail on a missing snapshot instead "
         "of\n"
         "                              writing it\n"
         "  -j, --jobs=<n>              Run the tests in <n> worker "
         "processes\n"
         "                              (0 = one per hardware thread)\n"
         "  --isolate                   Run every test in its own process, "
         "so a\n"
         "                              crash fails that test only\n"
         "  -h, --help                  Show this help\n"
         "\n"
         "Exit codes: 0 all passed, 1 a test failed, 2 bad command line or\n"
         "no test matched --filter, 3 a hook threw, 4 a test crashed.\n";
}

namespace detail {

/**
 * @brief Reads a non-negative decimal number of at most 12 digits.
 * @param text The option's value.
 * @param out Receives the number.
 * @return False when `text` is empty, too long or not only digits.
 */
inline bool parseMilliseconds(const std::string &text, long long &out) {
  if (text.empty() || text.size() > 12)
    return false;
  for (const char c : text) {
    if (c < '0' || c > '9')
      return false;
  }
  out = std::strtoll(text.c_str(), nullptr, 10);
  return true;
}

/// @brief Reads an environment variable.
/// @param name Its name.
/// @return Its value, or nothing when it is not set.
inline std::optional<std::string> environment(const char *name) {
#if defined(_WIN32)
  char *value = nullptr;
  std::size_t length = 0;
  if (_dupenv_s(&value, &length, name) != 0 || value == nullptr)
    return std::nullopt;
  std::string out(value);
  std::free(value);
  return out;
#else
  const char *value = std::getenv(name);
  if (value == nullptr)
    return std::nullopt;
  return std::string(value);
#endif
}

/**
 * @brief Reads a shard `<index>` and `<total>` into `opts`. Both are decimal
 * numbers with 1 <= index <= total.
 * @param index The shard to run.
 * @param total The number of shards.
 * @param opts Receives ShardIndex and ShardTotal.
 * @return False when they are not valid.
 */
inline bool parseShard(const std::string &index, const std::string &total,
                       Options &opts) {
  long long i = 0;
  long long n = 0;
  if (!parseMilliseconds(index, i) || !parseMilliseconds(total, n) || i < 1 ||
      i > n)
    return false;
  opts.ShardIndex = static_cast<std::uint64_t>(i);
  opts.ShardTotal = static_cast<std::uint64_t>(n);
  return true;
}

#if defined(_WIN32)
/// Split a Windows command line the way the C runtime builds argv: spaces
/// and tabs separate arguments; `"` toggles quoting; `""` inside quotes is a
/// quote; 2n backslashes before a `"` are n backslashes (and the quote
/// toggles), 2n+1 are n backslashes and a literal quote; other backslashes
/// are literal. The program name (first argument) ends at the next space, or
/// at the closing quote, with no backslash rule.
/// @param line The command line, from GetCommandLineW().
/// @return The arguments, the program name first.
inline std::vector<std::wstring> splitCommandLine(const wchar_t *line) {
  std::vector<std::wstring> args;
  const wchar_t *p = line;

  std::wstring program;
  if (*p == L'"') {
    for (++p; *p != L'\0' && *p != L'"'; ++p)
      program += *p;
    if (*p == L'"')
      ++p;
  } else {
    for (; *p != L'\0' && *p != L' ' && *p != L'\t'; ++p)
      program += *p;
  }
  args.push_back(program);

  while (true) {
    while (*p == L' ' || *p == L'\t')
      ++p;
    if (*p == L'\0')
      break;
    std::wstring arg;
    bool quoted = false;
    while (*p != L'\0' && (quoted || (*p != L' ' && *p != L'\t'))) {
      std::size_t backslashes = 0;
      while (*p == L'\\') {
        ++backslashes;
        ++p;
      }
      if (*p == L'"') {
        arg.append(backslashes / 2, L'\\');
        if (backslashes % 2 == 1) {
          arg += L'"';
          ++p;
        } else if (quoted && p[1] == L'"') {
          arg += L'"';
          p += 2;
        } else {
          quoted = !quoted;
          ++p;
        }
      } else {
        arg.append(backslashes, L'\\');
        if (*p != L'\0' && (quoted || (*p != L' ' && *p != L'\t'))) {
          arg += *p;
          ++p;
        }
      }
    }
    args.push_back(arg);
  }
  return args;
}

/// @brief UTF-16 to UTF-8.
/// @param text UTF-16 text.
/// @return The same text in UTF-8.
inline std::string toUtf8(const std::wstring &text) {
  if (text.empty())
    return std::string();
  const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                       static_cast<int>(text.size()), nullptr,
                                       0, nullptr, nullptr);
  std::string out(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), size, nullptr, nullptr);
  return out;
}
#endif // defined(_WIN32)

} // namespace detail

/**
 * @brief The arguments of `main`, in UTF-8.
 *
 * On Windows, `argv` is in the ANSI code page, so a test name such as
 * "café" given to `--exact` or `--filter` does not match. This rebuilds the
 * arguments from the UTF-16 command line of the process instead. It falls
 * back to `argv` when the two disagree on the number of arguments (`argv`
 * then is not the process's own). Elsewhere it returns `argv` unchanged.
 *
 * @param argc The argument count given to `main`.
 * @param argv The arguments given to `main`.
 * @return The arguments in UTF-8, the program name first.
 */
inline std::vector<std::string> utf8Arguments(int argc,
                                              const char *const *argv) {
#if defined(_WIN32)
  const auto wide = detail::splitCommandLine(GetCommandLineW());
  if (wide.size() == static_cast<std::size_t>(argc)) {
    std::vector<std::string> args;
    for (const auto &arg : wide)
      args.push_back(detail::toUtf8(arg));
    return args;
  }
#endif
  return std::vector<std::string>(argv, argv + argc);
}

/**
 * @brief Parse the command line. Never throws and never exits: errors are
 *        reported through Options::Error.
 *
 * Both `--name=value` and `--name value` are accepted.
 *
 * @param argc The argument count, the program name included.
 * @param argv The arguments, in UTF-8 (see utf8Arguments()).
 * @return The options; Options::Error is set when one is invalid.
 */
inline Options parse(int argc, const char *const *argv) {
  Options opts;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];

    if (arg == "-h" || arg == "--help") {
      opts.Help = true;
      continue;
    }

    if (arg == "-e" || arg == "--regex") {
      opts.Regex = true;
      continue;
    }

    if (arg == "--summary-only") {
      opts.SummaryOnly = true;
      continue;
    }

    if (arg == "--no-random") {
      opts.Randomize = false;
      continue;
    }

    if (arg == "-ff" || arg == "--failed-first") {
      opts.FailedFirst = true;
      continue;
    }

    if (arg == "--failed-first-only") {
      opts.FailedFirst = true;
      opts.FailedFirstOnly = true;
      continue;
    }

    if (arg == "-u" || arg == "--update-snapshots") {
      opts.UpdateSnapshots = true;
      continue;
    }

    if (arg == "--ci") {
      opts.Ci = true;
      continue;
    }

    if (arg == "--no-cache") {
      opts.NoCache = true;
      continue;
    }

    if (arg == "--benchmark") {
      opts.Benchmark = true;
      continue;
    }

    if (arg == "--detect-leaks") {
      opts.DetectLeaks = true;
      continue;
    }

    if (arg == "--isolate") {
      opts.Isolate = true;
      continue;
    }

    if (arg == "--cest-isolated-child") {
      opts.IsolatedChild = true;
      continue;
    }

    if (arg == "--cest-worker") {
      opts.IsolatedChild = true;
      opts.Worker = true;
      continue;
    }

    if (arg.rfind("-j", 0) == 0 && arg.rfind("--", 0) != 0) {
      std::string value = arg.substr(2);
      if (value.empty()) {
        if (i + 1 >= argc) {
          opts.Error = "'-j' expects a number of jobs";
          return opts;
        }
        value = argv[++i];
      }
      if (!detail::parseMilliseconds(value, opts.Jobs)) {
        opts.Error = "'-j' expects a number of jobs, got '" + value + "'";
        return opts;
      }
      continue;
    }

    if (arg.rfind("--", 0) != 0) {
      opts.Error = "unexpected argument '" + arg + "'";
      return opts;
    }

    std::string name = arg.substr(2);
    std::string value;
    const auto eq = name.find('=');
    if (eq != std::string::npos) {
      value = name.substr(eq + 1);
      name = name.substr(0, eq);
    } else if (name == "reporter" || name == "output" ||
               name == "slow-threshold" || name == "filter" || name == "seed" ||
               name == "cache-path" || name == "exact" || name == "jobs" ||
               name == "snapshot-dir" || name == "exclude" || name == "tag" ||
               name == "exclude-tag") {
      if (i + 1 >= argc) {
        opts.Error = "option '--" + name + "' requires a value";
        return opts;
      }
      value = argv[++i];
    }

    if (name == "reporter") {
      ReporterSpec spec;
      const auto colon = value.find(':');
      spec.Kind = value.substr(0, colon);
      if (colon != std::string::npos)
        spec.Path = value.substr(colon + 1);

      if (spec.Kind != "console" && spec.Kind != "junit" &&
          spec.Kind != "github" && spec.Kind != "json" && spec.Kind != "tap") {
        opts.Error = "unknown reporter '" + spec.Kind + "'";
        return opts;
      }
      if (spec.Kind == "console" && !spec.Path.empty()) {
        opts.Error = "the console reporter does not take a file";
        return opts;
      }
      if (colon != std::string::npos && spec.Path.empty()) {
        opts.Error = "empty file in '--reporter=" + value + "'";
        return opts;
      }
      opts.Reporters.push_back(std::move(spec));
    } else if (name == "output") {
      if (value.empty()) {
        opts.Error = "'--output' requires a file name";
        return opts;
      }
      opts.Output = value;
    } else if (name == "slow-threshold") {
      if (!detail::parseMilliseconds(value, opts.SlowThresholdMs)) {
        opts.Error = "'--slow-threshold' expects a number of milliseconds, "
                     "got '" +
                     value + "'";
        return opts;
      }
    } else if (name == "exclude") {
      if (value.empty()) {
        opts.Error = "'--exclude' requires a pattern";
        return opts;
      }
      opts.Exclude = value;
    } else if (name == "tag" || name == "exclude-tag") {
      if (value.empty()) {
        opts.Error = "'--" + name + "' requires a tag";
        return opts;
      }
      (name == "tag" ? opts.Tags : opts.ExcludedTags).push_back(value);
    } else if (name == "filter") {
      if (value.empty()) {
        opts.Error = "'--filter' requires a pattern";
        return opts;
      }
      opts.Filter = value;
    } else if (name == "exact") {
      if (value.empty()) {
        opts.Error = "'--exact' requires a test path";
        return opts;
      }
      opts.Exact = value;
    } else if (name == "list-tests") {
      if (value.empty() || value == "text") {
        opts.List = ListFormat::Text;
      } else if (value == "json") {
        opts.List = ListFormat::Json;
      } else {
        opts.Error =
            "'--list-tests' expects 'text' or 'json', got '" + value + "'";
        return opts;
      }
    } else if (name == "cest-property-seed") {
      long long seed = 0;
      if (!detail::parseMilliseconds(value, seed)) {
        opts.Error = "'--cest-property-seed' expects a non-negative integer";
        return opts;
      }
      opts.PropertySeed = static_cast<std::uint64_t>(seed);
    } else if (name == "cest-death-child") {
      if (!detail::parseMilliseconds(value, opts.DeathChild) ||
          opts.DeathChild == 0) {
        opts.Error = "'--cest-death-child' expects a positive index";
        return opts;
      }
    } else if (name == "snapshot-dir") {
      if (value.empty()) {
        opts.Error = "'--snapshot-dir' expects a directory";
        return opts;
      }
      opts.SnapshotDir = value;
    } else if (name == "bail") {
      if (value.empty()) {
        opts.Bail = 1;
      } else if (!detail::parseMilliseconds(value, opts.Bail) ||
                 opts.Bail == 0) {
        opts.Error = "'--bail' expects a positive number of failures, got '" +
                     value + "'";
        return opts;
      }
    } else if (name == "slowest") {
      if (value.empty()) {
        opts.Slowest = 10;
      } else if (!detail::parseMilliseconds(value, opts.Slowest) ||
                 opts.Slowest == 0) {
        opts.Error = "'--slowest' expects a positive number of tests, got '" +
                     value + "'";
        return opts;
      }
    } else if (name == "benchmark-samples") {
      if (!detail::parseMilliseconds(value, opts.BenchmarkSamples) ||
          opts.BenchmarkSamples == 0 ||
          opts.BenchmarkSamples > (std::numeric_limits<int>::max)()) {
        opts.Error =
            "'--benchmark-samples' expects a positive number of samples, "
            "got '" +
            value + "'";
        return opts;
      }
      opts.Benchmark = true; // Asking for samples asks for benchmarks.
    } else if (name == "property-cases") {
      if (!detail::parseMilliseconds(value, opts.PropertyCases) ||
          opts.PropertyCases == 0 ||
          opts.PropertyCases > (std::numeric_limits<int>::max)()) {
        opts.Error =
            "'--property-cases' expects a positive number of cases, got '" +
            value + "'";
        return opts;
      }
    } else if (name == "repeat") {
      if (!detail::parseMilliseconds(value, opts.Repeat) || opts.Repeat == 0) {
        opts.Error =
            "'--repeat' expects a positive number of runs, got '" + value + "'";
        return opts;
      }
    } else if (name == "retries") {
      if (!detail::parseMilliseconds(value, opts.Retries)) {
        opts.Error =
            "'--retries' expects a number of retries, got '" + value + "'";
        return opts;
      }
    } else if (name == "jobs") {
      if (!detail::parseMilliseconds(value, opts.Jobs)) {
        opts.Error = "'--jobs' expects a number of jobs, got '" + value + "'";
        return opts;
      }
    } else if (name == "timeout") {
      if (!detail::parseMilliseconds(value, opts.TimeoutMs) ||
          opts.TimeoutMs == 0) {
        opts.Error = "'--timeout' expects a positive number of milliseconds, "
                     "got '" +
                     value + "'";
        return opts;
      }
    } else if (name == "shard") {
      const auto slash = value.find('/');
      if (slash == std::string::npos ||
          !detail::parseShard(value.substr(0, slash), value.substr(slash + 1),
                              opts)) {
        opts.Error = "'--shard' expects <index>/<total> with 1 <= index <= "
                     "total, got '" +
                     value + "'";
        return opts;
      }
    } else if (name == "seed") {
      long long seed = 0;
      if (!detail::parseMilliseconds(value, seed)) {
        opts.Error =
            "'--seed' expects a non-negative integer, got '" + value + "'";
        return opts;
      }
      opts.HasSeed = true;
      opts.Seed = static_cast<std::uint64_t>(seed);
    } else if (name == "cache-path") {
      if (value.empty()) {
        opts.Error = "'--cache-path' requires a directory";
        return opts;
      }
      opts.CachePath = value;
    } else {
      opts.Error = "unknown option '--" + name + "'";
      return opts;
    }
  }

  if (opts.ShardTotal == 0) {
    const auto index = detail::environment("CEST_SHARD_INDEX");
    const auto total = detail::environment("CEST_TOTAL_SHARDS");
    if (index || total) {
      if (!index || !total || !detail::parseShard(*index, *total, opts)) {
        opts.Error = "CEST_SHARD_INDEX and CEST_TOTAL_SHARDS must both be "
                     "set, with 1 <= index <= total (got '" +
                     index.value_or("") + "' and '" + total.value_or("") + "')";
        return opts;
      }
    }
  }

  if (opts.Regex && opts.Filter.empty() && opts.Exclude.empty()) {
    opts.Error = "'--regex' requires '--filter' or '--exclude'";
    return opts;
  }

  if (!opts.Exact.empty() && !opts.Filter.empty()) {
    opts.Error = "'--exact' and '--filter' cannot be used together";
    return opts;
  }

  if (opts.HasSeed && !opts.Randomize) {
    opts.Error = "'--seed' and '--no-random' cannot be used together";
    return opts;
  }

  if (opts.NoCache && opts.FailedFirst) {
    opts.Error = "'--failed-first' needs the failure cache; remove "
                 "'--no-cache'";
    return opts;
  }

  if (!opts.Output.empty()) {
    bool hasJUnit = false;
    for (const auto &r : opts.Reporters)
      hasJUnit = hasJUnit || r.Kind == "junit";
    if (!hasJUnit)
      opts.Error = "'--output' requires '--reporter=junit'";
  }

  return opts;
}

} // namespace cli

} // namespace cest

#endif // CEST_CLI_HPP
