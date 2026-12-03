#ifndef CLI_HPP
#define CLI_HPP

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
               name == "slow-threshold" || name == "filter") {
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
    } else {
      opts.Error = "unknown option '--" + name + "'";
      return opts;
    }
  }

  if (opts.Regex && opts.Filter.empty()) {
    opts.Error = "'--regex' requires '--filter'";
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

#endif // CLI_HPP
