#ifndef CEST_CLI_HPP
#define CEST_CLI_HPP

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace cest {

namespace cli {

/// One `--reporter=<kind>[:<path>]` occurrence.
struct ReporterSpec {
  std::string Kind; ///< "console" or "junit".
  std::string Path; ///< Output file (junit only). May be empty.
};

/// Result of parsing the command line.
struct Options {
  std::vector<ReporterSpec> Reporters;
  std::string Output;            ///< `--output=<file>` (junit default path).
  long long SlowThresholdMs = 0; ///< `--slow-threshold=<ms>`, 0 = disabled.
  std::string Filter;            ///< `--filter=<pattern>`, empty = no filter.
  bool Regex = false;            ///< `-e` / `--regex`: Filter is a regex.
  bool SummaryOnly = false;      ///< `--summary-only`: one summary line.
  bool Randomize = true;         ///< Cleared by `--no-random`.
  bool HasSeed = false;          ///< `--seed=<N>` was given.
  std::uint64_t Seed = 0;        ///< Value of `--seed`.
  bool FailedFirst = false;      ///< `--failed-first` / `-ff`.
  bool FailedFirstOnly = false;  ///< `--failed-first-only`.
  bool NoCache = false;          ///< `--no-cache`.
  std::string CachePath = ".cest-cache"; ///< `--cache-path <dir>`.
  bool Help = false;
  std::string Error; ///< Non-empty when the command line is invalid.
};

inline const char *usage() {
  return "Usage: <test-binary> [options]\n"
         "\n"
         "Options:\n"
         "  --reporter=<kind>[:<file>]  Add a reporter. Repeatable.\n"
         "                              kinds: console (default), junit\n"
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
         "  -e, --regex                 Treat --filter as a regular "
         "expression\n"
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
         "  -h, --help                  Show this help\n"
         "\n"
         "Exit codes: 0 all passed, 1 a test failed, 2 bad command line or\n"
         "no test matched --filter, 3 a hook threw.\n";
}

namespace detail {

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

} // namespace detail

/**
 * @brief Parse the command line. Never throws and never exits: errors are
 *        reported through Options::Error.
 *
 * Both `--name=value` and `--name value` are accepted.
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

    if (arg == "--no-cache") {
      opts.NoCache = true;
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
               name == "cache-path") {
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

      if (spec.Kind != "console" && spec.Kind != "junit") {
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
    } else if (name == "filter") {
      if (value.empty()) {
        opts.Error = "'--filter' requires a pattern";
        return opts;
      }
      opts.Filter = value;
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

  if (opts.Regex && opts.Filter.empty()) {
    opts.Error = "'--regex' requires '--filter'";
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
