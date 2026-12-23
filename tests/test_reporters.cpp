#include "cest/core.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

using std::chrono::milliseconds;
using std::chrono::nanoseconds;

cest::utils::Suite makeSuite(const std::string &name, bool root = false,
                             const std::string &file = "") {
  cest::utils::Suite s;
  s.Name = name;
  s.File = file;
  s.IsTestSuiteRoot = root;
  return s;
}

cest::utils::TestCase makeTest(const std::string &name) {
  cest::utils::TestCase t;
  t.Name = name;
  return t;
}

/// Fails with the full text when `haystack` has no `needle` substring.
/// (toContain on a std::string looks for a char, not a substring.)
void expectContains(const std::string &haystack, const std::string &needle) {
  if (haystack.find(needle) == std::string::npos)
    throw cest::AssertionError("expected \"" + haystack + "\"\nto contain \"" +
                               needle + "\"");
}

/// Feeds the same event sequence the Runner would produce for:
///
///   file "a.cpp"
///     describe "outer"
///       describe "inner"
///         it "passes"           (5 ms)
///         it "fails"            (12 ms)
///         it "is skipped"
///     hook error in "outer"
std::string junitFor() {
  std::ostringstream out;
  cest::reporters::JUnitReporter r(out);

  const auto root = makeSuite("", true, "a.cpp");
  const auto outer = makeSuite("outer");
  const auto inner = makeSuite("inner");

  r.onRunStart(0, true);
  r.onSuiteStart(root, 0);
  r.onSuiteStart(outer, 0);
  r.onSuiteStart(inner, 1);
  r.onTestPass(makeTest("passes"), milliseconds(5));
  r.onTestFail(makeTest("fails"), "expected 1 to be 2\nsecond line",
               milliseconds(12));
  r.onTestSkip(makeTest("is skipped"));
  r.onSuiteEnd(inner, 1);
  r.onHookError(outer, "afterAll", "boom");
  r.onSuiteEnd(outer, 0);
  r.onSuiteEnd(root, 0);
  r.onRunEnd(1, 1, 1);

  return out.str();
}

/// Parse helper: builds an argv from a list of strings.
cest::cli::Options parseArgs(const std::vector<std::string> &args) {
  std::vector<const char *> argv{"cest"};
  for (const auto &a : args)
    argv.push_back(a.c_str());
  return cest::cli::parse(static_cast<int>(argv.size()), argv.data());
}

/// Runs `body` while std::cout is redirected, and returns what was printed.
template <typename F> std::string captureCout(F body) {
  std::ostringstream captured;
  auto *previous = std::cout.rdbuf(captured.rdbuf());
  body();
  std::cout.rdbuf(previous);
  return captured.str();
}

/// Drives a ConsoleReporter through one passing test of the given duration.
std::string consoleFor(cest::reporters::ConsoleReporter &r, nanoseconds d) {
  const auto root = makeSuite("", true, "b.cpp");
  return captureCout([&]() {
    r.onRunStart(0, true);
    r.onSuiteStart(root, 0);
    r.onTestPass(makeTest("timed"), d);
    r.onSuiteEnd(root, 0);
    r.onRunEnd(1, 0, 0);
  });
}

} // namespace

TEST_SUITE("JUnitReporter") {
  cest::describe("XML escaping", []() {
    cest::it("escapes the five predefined entities", []() {
      cest::expect(cest::reporters::JUnitReporter::escape("a&b<c>d\"e'f"))
          .toBe(std::string("a&amp;b&lt;c&gt;d&quot;e&apos;f"));
    });

    cest::it("escapes line breaks so attributes stay on one line", []() {
      cest::expect(cest::reporters::JUnitReporter::escape("x\ny"))
          .toBe(std::string("x&#10;y"));
    });

    cest::it("replaces characters that are illegal in XML 1.0", []() {
      cest::expect(cest::reporters::JUnitReporter::escape(std::string("a\x01"
                                                                      "b")))
          .toBe(std::string("a?b"));
    });

    cest::it("leaves plain text untouched", []() {
      cest::expect(cest::reporters::JUnitReporter::escape("hello world"))
          .toBe(std::string("hello world"));
    });
  });

  cest::describe("report structure", []() {
    cest::it("starts with an XML declaration", []() {
      cest::expect(junitFor().rfind("<?xml version=\"1.0\"", 0)).toBe(0u);
    });

    cest::it("flattens nested describes into dotted names", []() {
      expectContains(junitFor(), std::string("name=\"outer.inner.passes\""));
    });

    cest::it("uses the file path as testsuite name and file attribute", []() {
      const std::string xml = junitFor();
      expectContains(xml, std::string("<testsuite name=\"a.cpp\""));
      expectContains(xml, std::string("file=\"a.cpp\""));
    });

    cest::it("uses the file name without extension as classname", []() {
      expectContains(junitFor(), std::string("classname=\"a\" name=\""));
    });

    cest::it(
        "strips the directories and keeps dots before the extension", []() {
          std::ostringstream out;
          cest::reporters::JUnitReporter r(out);
          const auto root = makeSuite("", true, "/src/tests/my.suite.test.cpp");
          r.onRunStart(0, true);
          r.onSuiteStart(root, 0);
          r.onTestPass(makeTest("t"), nanoseconds{0});
          r.onSuiteEnd(root, 0);
          r.onRunEnd(1, 0, 0);
          expectContains(out.str(), std::string("classname=\"my.suite.test\""));
          expectContains(out.str(),
                         std::string("file=\"/src/tests/my.suite.test.cpp\""));
        });

    cest::it("omits the file attribute outside a TEST_SUITE", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      r.onRunStart(0, true);
      r.onTestPass(makeTest("loose"), nanoseconds{0});
      r.onRunEnd(1, 0, 0);
      expectContains(out.str(), std::string("<testsuite name=\"cest\""));
      expectContains(out.str(),
                     std::string("classname=\"cest\" name=\"loose\" time="));
    });

    cest::it("reports totals", []() {
      expectContains(junitFor(),
                     std::string("tests=\"4\" failures=\"1\" errors=\"1\" "
                                 "skipped=\"1\""));
    });

    cest::it("reports durations in seconds", []() {
      const std::string xml = junitFor();
      expectContains(xml, std::string("name=\"outer.inner.passes\" "
                                      "file=\"a.cpp\" time=\"0.005\""));
      expectContains(xml, std::string("name=\"outer.inner.fails\" "
                                      "file=\"a.cpp\" time=\"0.012\""));
    });

    cest::it("emits <skipped/> for skipped tests",
             []() { expectContains(junitFor(), std::string("<skipped/>")); });

    cest::it("emits <failure> with the first line as message", []() {
      const std::string xml = junitFor();
      expectContains(xml,
                     std::string("<failure message=\"expected 1 to be 2\""));
      expectContains(xml, std::string("second line</failure>"));
    });

    cest::it("emits <error> for hook errors", []() {
      const std::string xml = junitFor();
      expectContains(xml, std::string("name=\"outer.afterAll\""));
      expectContains(xml,
                     std::string("<error message=\"afterAll threw: boom\""));
    });

    cest::it("escapes names and messages in the output", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      const auto root = makeSuite("", true, "a.cpp");
      r.onRunStart(0, true);
      r.onSuiteStart(root, 0);
      r.onTestFail(makeTest("a<b & \"c\""), "x < y", milliseconds(1));
      r.onSuiteEnd(root, 0);
      r.onRunEnd(0, 1, 0);

      expectContains(out.str(),
                     std::string("name=\"a&lt;b &amp; &quot;c&quot;\""));
      expectContains(out.str(), std::string(">x &lt; y</failure>"));
    });

    cest::it("emits one testsuite per file", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      const auto a = makeSuite("", true, "a.cpp");
      const auto b = makeSuite("", true, "b.cpp");
      r.onRunStart(0, true);
      r.onSuiteStart(a, 0);
      r.onTestPass(makeTest("one"), milliseconds(1));
      r.onSuiteEnd(a, 0);
      r.onSuiteStart(b, 0);
      r.onTestPass(makeTest("two"), milliseconds(1));
      r.onSuiteEnd(b, 0);
      r.onRunEnd(2, 0, 0);

      expectContains(out.str(), std::string("<testsuite name=\"a.cpp\""));
      expectContains(out.str(), std::string("<testsuite name=\"b.cpp\""));
    });
  });
}

TEST_SUITE("Command line") {
  cest::describe("defaults", []() {
    cest::it("has no reporter and no threshold without arguments", []() {
      const auto o = parseArgs({});
      cest::expect(o.Error.empty()).toBeTruthy();
      cest::expect(o.Reporters.size()).toBe(std::size_t{0});
      cest::expect(o.SlowThresholdMs).toBe(0LL);
      cest::expect(o.Help).toBeFalsy();
    });
  });

  cest::describe("--reporter", []() {
    cest::it("accepts a bare kind", []() {
      const auto o = parseArgs({"--reporter=console"});
      cest::expect(o.Reporters.size()).toBe(std::size_t{1});
      cest::expect(o.Reporters[0].Kind).toBe(std::string("console"));
    });

    cest::it("accepts kind:path", []() {
      const auto o = parseArgs({"--reporter=junit:out/results.xml"});
      cest::expect(o.Reporters[0].Kind).toBe(std::string("junit"));
      cest::expect(o.Reporters[0].Path).toBe(std::string("out/results.xml"));
    });

    cest::it("keeps a Windows drive letter in the path", []() {
      const auto o = parseArgs({"--reporter=junit:C:/tmp/r.xml"});
      cest::expect(o.Reporters[0].Path).toBe(std::string("C:/tmp/r.xml"));
    });

    cest::it("can be repeated", []() {
      const auto o =
          parseArgs({"--reporter=console", "--reporter=junit:r.xml"});
      cest::expect(o.Reporters.size()).toBe(std::size_t{2});
    });

    cest::it("accepts the value as a separate argument", []() {
      const auto o = parseArgs({"--reporter", "junit"});
      cest::expect(o.Error.empty()).toBeTruthy();
      cest::expect(o.Reporters[0].Kind).toBe(std::string("junit"));
    });

    cest::it("rejects an unknown reporter", []() {
      expectContains(parseArgs({"--reporter=xml"}).Error,
                     std::string("unknown reporter"));
    });

    cest::it("accepts github, json and tap, with or without a file", []() {
      for (const char *kind : {"github", "json", "tap"}) {
        const auto bare = parseArgs({std::string("--reporter=") + kind});
        cest::expect(bare.Error).toBe(std::string());
        cest::expect(bare.Reporters[0].Kind).toBe(std::string(kind));
        const auto file =
            parseArgs({std::string("--reporter=") + kind + ":out.txt"});
        cest::expect(file.Reporters[0].Path).toBe(std::string("out.txt"));
      }
    });

    cest::it("rejects a file on the console reporter", []() {
      cest::expect(parseArgs({"--reporter=console:x"}).Error.empty())
          .toBeFalsy();
    });
  });

  cest::describe("--output", []() {
    cest::it("is accepted together with a junit reporter", []() {
      const auto o = parseArgs({"--reporter=junit", "--output=results.xml"});
      cest::expect(o.Error.empty()).toBeTruthy();
      cest::expect(o.Output).toBe(std::string("results.xml"));
    });

    cest::it("is rejected without a junit reporter", []() {
      cest::expect(parseArgs({"--output=results.xml"}).Error.empty())
          .toBeFalsy();
    });
  });

  cest::describe("--slow-threshold", []() {
    cest::it("parses a number of milliseconds", []() {
      cest::expect(parseArgs({"--slow-threshold=250"}).SlowThresholdMs)
          .toBe(250LL);
    });

    cest::it("rejects non-numeric values", []() {
      cest::expect(parseArgs({"--slow-threshold=fast"}).Error.empty())
          .toBeFalsy();
      cest::expect(parseArgs({"--slow-threshold=-5"}).Error.empty())
          .toBeFalsy();
    });

    cest::it("requires a value", []() {
      cest::expect(parseArgs({"--slow-threshold"}).Error.empty()).toBeFalsy();
    });
  });

  cest::describe("--filter and --regex", []() {
    cest::it("stores the pattern", []() {
      const auto o = parseArgs({"--filter=nested suite"});
      cest::expect(o.Error.empty()).toBeTruthy();
      cest::expect(o.Filter).toBe(std::string("nested suite"));
      cest::expect(o.Regex).toBeFalsy();
    });

    cest::it("accepts the pattern as a separate argument", []() {
      cest::expect(parseArgs({"--filter", "MockFn"}).Filter)
          .toBe(std::string("MockFn"));
    });

    cest::it("turns on regex mode with -e and --regex", []() {
      cest::expect(parseArgs({"--filter=a.*b", "-e"}).Regex).toBeTruthy();
      cest::expect(parseArgs({"--filter=a.*b", "--regex"}).Regex).toBeTruthy();
    });

    cest::it("rejects --regex without --filter", []() {
      cest::expect(parseArgs({"--regex"}).Error.empty()).toBeFalsy();
    });

    cest::it("rejects an empty pattern", []() {
      cest::expect(parseArgs({"--filter="}).Error.empty()).toBeFalsy();
    });
  });

  cest::describe("--summary-only", []() {
    cest::it("is off by default and on when passed", []() {
      cest::expect(parseArgs({}).SummaryOnly).toBeFalsy();
      cest::expect(parseArgs({"--summary-only"}).SummaryOnly).toBeTruthy();
    });
  });

  cest::describe("--tag, --exclude-tag and --exclude", []() {
    cest::it("collects repeated tags", []() {
      const auto o =
          parseArgs({"--tag=slow", "--tag", "gpu", "--exclude-tag=network"});
      cest::expect(o.Error).toBe(std::string());
      cest::expect(o.Tags).toEqual(std::vector<std::string>{"slow", "gpu"});
      cest::expect(o.ExcludedTags).toEqual(std::vector<std::string>{"network"});
    });

    cest::it("reads --exclude, which -e turns into a regex", []() {
      const auto o = parseArgs({"-e", "--exclude=^legacy"});
      cest::expect(o.Error).toBe(std::string());
      cest::expect(o.Exclude).toBe(std::string("^legacy"));
      cest::expect(o.Regex).toBe(true);
    });

    cest::it("rejects empty values", []() {
      expectContains(parseArgs({"--tag="}).Error, "'--tag' requires a tag");
      expectContains(parseArgs({"--exclude-tag="}).Error,
                     "'--exclude-tag' requires a tag");
      expectContains(parseArgs({"--exclude="}).Error,
                     "'--exclude' requires a pattern");
    });

    cest::it("still needs a pattern for -e", []() {
      expectContains(parseArgs({"-e"}).Error,
                     "'--regex' requires '--filter' or '--exclude'");
    });
  });

  cest::describe("--bail, --repeat and --retries", []() {
    cest::it("defaults to no bail, one run and no retries", []() {
      const auto o = parseArgs({});
      cest::expect(o.Bail).toBe(0LL);
      cest::expect(o.Repeat).toBe(1LL);
      cest::expect(o.Retries).toBe(0LL);
    });

    cest::it("reads --bail with or without a count", []() {
      cest::expect(parseArgs({"--bail"}).Bail).toBe(1LL);
      cest::expect(parseArgs({"--bail=3"}).Bail).toBe(3LL);
    });

    cest::it("reads --repeat and --retries", []() {
      cest::expect(parseArgs({"--repeat=5"}).Repeat).toBe(5LL);
      cest::expect(parseArgs({"--retries=2"}).Retries).toBe(2LL);
      cest::expect(parseArgs({"--retries=0"}).Retries).toBe(0LL);
    });

    cest::it("rejects zero and non-numbers", []() {
      expectContains(parseArgs({"--bail=0"}).Error, "'--bail' expects");
      expectContains(parseArgs({"--bail=x"}).Error, "'--bail' expects");
      expectContains(parseArgs({"--repeat=0"}).Error, "'--repeat' expects");
      expectContains(parseArgs({"--retries=-1"}).Error, "'--retries' expects");
    });
  });

  cest::describe("command line errors", []() {
    cest::it("rejects bad values", []() {
      expectContains(parseArgs({"--slow-threshold=1234567890123"}).Error,
                     "--slow-threshold");
      expectContains(parseArgs({"--slow-threshold=12a"}).Error,
                     "--slow-threshold");
      expectContains(parseArgs({"--reporter=json:"}).Error,
                     "empty file in '--reporter=json:'");
      expectContains(parseArgs({"--reporter=console:x.txt"}).Error,
                     "does not take a file");
      expectContains(parseArgs({"--output="}).Error,
                     "'--output' requires a file name");
      expectContains(parseArgs({"--cache-path="}).Error,
                     "'--cache-path' requires a directory");
      expectContains(parseArgs({"--cest-death-child=0"}).Error,
                     "expects a positive index");
      expectContains(parseArgs({"--benchmark-samples=99999999999"}).Error,
                     "'--benchmark-samples' expects");
      expectContains(parseArgs({"--repeat=0"}).Error, "--repeat");
    });

    cest::it("takes the value of a long option from the next argument", []() {
      const auto o = parseArgs({"--exclude-tag", "slow", "--tag", "fast"});
      cest::expect(o.Error).toBe(std::string());
      cest::expect(o.ExcludedTags.size()).toBe(size_t(1));
      expectContains(parseArgs({"--exclude-tag"}).Error,
                     "option '--exclude-tag' requires a value");
      expectContains(parseArgs({"--snapshot-dir"}).Error,
                     "option '--snapshot-dir' requires a value");
    });

    cest::it("allows --output only with a junit reporter", []() {
      cest::expect(
          parseArgs({"--reporter=json", "--reporter=junit", "--output=r.xml"})
              .Error)
          .toBe(std::string());
      expectContains(parseArgs({"--reporter=json", "--output=r.xml"}).Error,
                     "'--output' requires '--reporter=junit'");
    });
  });

  cest::describe("--benchmark", []() {
    cest::it("is off by default; --benchmark-samples implies it", []() {
      cest::expect(parseArgs({}).Benchmark).toBe(false);
      cest::expect(parseArgs({"--benchmark"}).Benchmark).toBe(true);
      const auto o = parseArgs({"--benchmark-samples=7"});
      cest::expect(o.Benchmark).toBe(true);
      cest::expect(o.BenchmarkSamples).toBe(7LL);
      expectContains(parseArgs({"--benchmark-samples=0"}).Error,
                     "'--benchmark-samples' expects");
      expectContains(parseArgs({"--benchmark-samples=x"}).Error,
                     "'--benchmark-samples' expects");
    });
  });

  cest::describe("--detect-leaks", []() {
    cest::it("is off by default", []() {
      cest::expect(parseArgs({}).DetectLeaks).toBe(false);
      cest::expect(parseArgs({"--detect-leaks"}).DetectLeaks).toBe(true);
    });

    cest::it("describes leaks with plurals", []() {
      cest::expect(cest::detail::describeLeaks({1, 1}))
          .toBe(std::string("leaked 1 allocation, 1 byte, during the test"));
      cest::expect(cest::detail::describeLeaks({2, 96}))
          .toBe(std::string("leaked 2 allocations, 96 bytes, during the test"));
    });

    cest::it("counts nothing without CEST_LEAK_DETECTION", []() {
      cest::detail::beginLeakWindow();
      auto *p = new int(1);
      const auto report = cest::detail::endLeakWindow();
      delete p;
      cest::expect(report.Count).toBe(0LL);
      cest::expect(cest::detail::GLeakCounters.Installed.load()).toBe(false);
    });
  });

  cest::describe("--property-cases", []() {
    cest::it("reads a count and rejects zero and non-numbers", []() {
      cest::expect(parseArgs({}).PropertyCases).toBe(0LL);
      cest::expect(parseArgs({"--property-cases=250"}).PropertyCases)
          .toBe(250LL);
      expectContains(parseArgs({"--property-cases=0"}).Error,
                     "'--property-cases' expects");
      expectContains(parseArgs({"--property-cases=x"}).Error,
                     "'--property-cases' expects");
      expectContains(parseArgs({"--property-cases=99999999999"}).Error,
                     "'--property-cases' expects");
    });

    cest::it("reads the seed an --isolate parent passes", []() {
      cest::expect(parseArgs({}).PropertySeed.has_value()).toBe(false);
      cest::expect(*parseArgs({"--cest-property-seed=77"}).PropertySeed)
          .toBe(std::uint64_t(77));
      expectContains(parseArgs({"--cest-property-seed=x"}).Error,
                     "'--cest-property-seed' expects");
    });
  });

  cest::describe("--slowest", []() {
    cest::it("is off by default and means 10 alone", []() {
      cest::expect(parseArgs({}).Slowest).toBe(0LL);
      cest::expect(parseArgs({"--slowest"}).Slowest).toBe(10LL);
      cest::expect(parseArgs({"--slowest=3"}).Slowest).toBe(3LL);
    });

    cest::it("rejects zero and non-numbers", []() {
      expectContains(parseArgs({"--slowest=0"}).Error, "'--slowest' expects");
      expectContains(parseArgs({"--slowest=x"}).Error, "'--slowest' expects");
    });

    cest::it("ranks the slowest first, ties by file then path", []() {
      using cest::detail::SlowRecord;
      using ms = std::chrono::milliseconds;
      const auto ranked = cest::detail::rankSlowest(
          {SlowRecord{ms(5), "b.t", "z.cpp"}, SlowRecord{ms(9), "a.t", "y.cpp"},
           SlowRecord{ms(5), "a.t", "z.cpp"}, SlowRecord{ms(5), "c.t", "a.cpp"},
           SlowRecord{ms(1), "d.t", "a.cpp"}},
          4);
      cest::expect(ranked.size()).toBe(size_t(4));
      cest::expect(ranked[0].Path).toBe(std::string("a.t"));
      cest::expect(ranked[1].File + ":" + ranked[1].Path)
          .toBe(std::string("a.cpp:c.t"));
      cest::expect(ranked[2].File + ":" + ranked[2].Path)
          .toBe(std::string("z.cpp:a.t"));
      cest::expect(ranked[3].File + ":" + ranked[3].Path)
          .toBe(std::string("z.cpp:b.t"));
      cest::expect(cest::detail::rankSlowest({}, 3).empty()).toBe(true);
    });

    cest::it("aligns the paths", []() {
      using cest::detail::SlowRecord;
      const std::string out = cest::detail::formatSlowest(
          {SlowRecord{std::chrono::milliseconds(1204), "net.downloads",
                      "n.cpp"},
           SlowRecord{std::chrono::milliseconds(63), "p.parses", "p.cpp"}});
      cest::expect(out).toBe(
          std::string("     1.204 s  net.downloads  n.cpp\n"
                      "     0.063 s  p.parses       p.cpp\n"));
    });
  });

  cest::describe("other arguments", []() {
    cest::it("recognises --help and -h", []() {
      cest::expect(parseArgs({"--help"}).Help).toBeTruthy();
      cest::expect(parseArgs({"-h"}).Help).toBeTruthy();
    });

    cest::it("rejects unknown options", []() {
      expectContains(parseArgs({"--nope"}).Error,
                     std::string("unknown option"));
    });

    cest::it("rejects stray positional arguments", []() {
      cest::expect(parseArgs({"stray"}).Error.empty()).toBeFalsy();
    });
  });
}

TEST_SUITE("File reporters: edge cases") {
  cest::describe("class names and test names", []() {
    cest::it("come from the file name, whatever its shape", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      const auto unnamed = makeSuite("");
      r.onRunStart(0, true);
      for (const std::string &file :
           {std::string(""), std::string("dir/.hidden"), std::string("plain"),
            std::string("dir\\sub\\b.cpp")}) {
        const auto root = makeSuite("", true, file);
        r.onSuiteStart(root, 0);
        r.onSuiteStart(unnamed, 1);
        r.onTestPass(makeTest("t"), milliseconds(1));
        r.onSuiteEnd(unnamed, 1);
        r.onSuiteEnd(root, 0);
      }
      r.onSuiteEnd(unnamed, 1); // Unbalanced: ignored.
      r.onRunEnd(4, 0, 0);
      const std::string xml = out.str();
      expectContains(xml, "classname=\"cest\"");
      expectContains(xml, "classname=\".hidden\"");
      expectContains(xml, "classname=\"plain\"");
      expectContains(xml, "classname=\"b\"");
      expectContains(xml, "name=\"t\"");
    });
  });

  cest::describe("a report that cannot be written", []() {
    cest::it("is reported on stderr, without throwing", []() {
      const auto blocker =
          std::filesystem::temp_directory_path() / "cest_report_blocker";
      std::filesystem::remove_all(blocker);
      {
        std::ofstream(blocker) << "a file, not a directory";
      }
      const std::string target = (blocker / "report.xml").string();
      std::ostringstream err;
      auto *previous = std::cerr.rdbuf(err.rdbuf());
      {
        cest::reporters::JUnitReporter junit(target);
        junit.onRunStart(0, true);
        junit.onRunEnd(0, 0, 0);
        cest::reporters::JsonReporter json(target);
        json.onRunStart(0, true);
        json.onRunEnd(0, 0, 0);
      }
      std::cerr.rdbuf(previous);
      std::filesystem::remove_all(blocker);
      expectContains(err.str(), "for writing the JUnit report");
      expectContains(err.str(), "for writing the json report");
    });
  });
}

TEST_SUITE("Console reporter summaries") {
  cest::describe("a run with every kind of result", []() {
    cest::it("is summed up in the table, every test shown", []() {
      cest::reporters::ConsoleReporter r(/*useTable=*/true,
                                         /*autoCompact=*/false);
      r.setSlowest(2);
      const auto first = makeSuite("", true, "first.cpp");
      const auto group = makeSuite("group");
      const auto second = makeSuite("", true, "second.cpp");
      cest::utils::BenchmarkResult skippedBench;
      skippedBench.Name = "later";
      skippedBench.TestPath = "group.passes";
      skippedBench.Skipped = true;
      const std::string out = captureCout([&]() {
        r.onRunStart(0, true);
        r.onFiltered(3);
        r.onSuiteStart(first, 0);
        r.onSuiteStart(group, 1);
        r.onTestPass(makeTest("passes"), milliseconds(2));
        r.onTestFail(makeTest("fails"), "expect(1).toBe(2)", milliseconds(1));
        r.onTestSkip(makeTest("is skipped"));
        r.onTestTodo(makeTest("is planned"));
        r.onBenchmark(skippedBench);
        r.onBenchmark(skippedBench);
        r.onSuiteEnd(group, 1);
        r.onHookError(first, "afterAll", "boom");
        r.onSuiteEnd(first, 0);
        r.onSuiteStart(second, 0);
        r.onTestPass(makeTest("also passes"), milliseconds(1));
        r.onSuiteEnd(second, 0);
        r.onRunEnd(2, 1, 1);
      });
      expectContains(out, "also passes");
      expectContains(out, "afterAll");
      expectContains(out, "2 skipped; run with --benchmark to measure them");
#if CEST_HAS_TABULATE
      expectContains(out, "1 failed, 1 passed, 2 total");
      expectContains(out, "3 tests excluded");
#endif
    });

    cest::it("has a table for an empty run too", []() {
      cest::reporters::ConsoleReporter r(/*useTable=*/true);
      r.setSlowest(3);
      const std::string out = captureCout([&]() {
        r.onRunStart(0, true);
        r.onRunEnd(0, 0, 0);
      });
#if CEST_HAS_TABULATE
      expectContains(out, "0 total");
#endif
      cest::expect(out.find("Slowest")).toBe(std::string::npos);
    });
  });
}

TEST_SUITE("Console reporter outside a file") {
  cest::describe("events before any test file", []() {
    cest::it("are ignored", []() {
      cest::reporters::ConsoleReporter r;
      const auto describe = makeSuite("loose", false, "x.cpp");
      const auto test = makeTest("stray");
      const std::string out = captureCout([&]() {
        r.onRunStart(0, true);
        r.onSuiteStart(describe, 1);
        r.onTestPass(test, milliseconds(1));
        r.onTestFail(test, "expect(1).toBe(2)", milliseconds(1));
        r.onTestSkip(test);
        r.onTestTodo(test);
        r.onTestRetried(test, 2, "first");
        r.onTestCrash(test, "crashed: SIGSEGV", milliseconds(1));
        r.onHookError(describe, "beforeAll", "boom");
        r.onSuiteEnd(describe, 1);
      });
      cest::expect(out.find("stray")).toBe(std::string::npos);
    });
  });
}

TEST_SUITE("Flaky tests in reports") {
  cest::describe("a test that passed when retried", []() {
    cest::it("is marked flaky by the console reporter", []() {
      cest::reporters::ConsoleReporter r;
      const auto root = makeSuite("", true, "c.cpp");
      const std::string out = captureCout([&]() {
        r.onRunStart(0, true);
        r.onSuiteStart(root, 0);
        r.onTestRetried(makeTest("wobbles"), 3, "expect(1).toBe(2)");
        r.onTestPass(makeTest("wobbles"), milliseconds(1));
        r.onTestPass(makeTest("steady"), milliseconds(1));
        r.onSuiteEnd(root, 0);
        r.onRunEnd(2, 0, 0);
      });
      // Each test's line, whether or not colours are on.
      const auto lineOf = [&out](const std::string &name) {
        const auto at = out.find(name);
        return out.substr(at, out.find('\n', at) - at);
      };
      expectContains(lineOf("wobbles"), "(flaky: passed on attempt 3)");
      cest::expect(lineOf("steady").find("flaky")).toBe(std::string::npos);
    });

    cest::it("gets its first failure in the JUnit <system-out>", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      const auto root = makeSuite("", true, "c.cpp");
      r.onRunStart(0, true);
      r.onSuiteStart(root, 0);
      r.onTestRetried(makeTest("wobbles"), 2, "expect(1).toBe(2)");
      r.onTestPass(makeTest("wobbles"), milliseconds(1));
      r.onTestPass(makeTest("steady"), milliseconds(1));
      r.onSuiteEnd(root, 0);
      r.onRunEnd(2, 0, 0);
      expectContains(out.str(),
                     "<system-out>flaky: passed on attempt 2&#10;first "
                     "failure:&#10;expect(1).toBe(2)</system-out>");
      expectContains(out.str(), "name=\"steady\" file=\"c.cpp\" "
                                "time=\"0.001\"/>");
    });
  });
}

namespace {

/// Counts what IReporter's defaults forward to.
struct SkipCounter : cest::reporters::IReporter {
  int Skips = 0;
  void onFocussed() override {}
  void onRunStart(uint64_t, bool) override {}
  void onSuiteStart(const cest::utils::Suite &, int) override {}
  void onSuiteEnd(const cest::utils::Suite &, int) override {}
  void onTestPass(const cest::utils::TestCase &, nanoseconds) override {}
  void onTestFail(const cest::utils::TestCase &, const std::string &,
                  nanoseconds) override {}
  void onTestSkip(const cest::utils::TestCase &) override { ++Skips; }
  void onHookError(const cest::utils::Suite &, const std::string &,
                   const std::string &) override {}
  void onRunEnd(int, int, int) override {}
};

} // namespace

TEST_SUITE("Todo tests in reports") {
  cest::describe("an it.todo test", []() {
    cest::it("is a skipped test for reporters that do not know todo", []() {
      SkipCounter r;
      r.onTestTodo(makeTest("later"));
      cest::expect(r.Skips).toBe(1);
    });

    cest::it("is a <skipped message=\"todo\"/> in JUnit", []() {
      std::ostringstream out;
      cest::reporters::JUnitReporter r(out);
      const auto root = makeSuite("", true, "d.cpp");
      r.onRunStart(0, true);
      r.onSuiteStart(root, 0);
      r.onTestTodo(makeTest("later"));
      r.onTestSkip(makeTest("off"));
      r.onSuiteEnd(root, 0);
      r.onRunEnd(0, 0, 1);
      expectContains(out.str(), "<skipped message=\"todo\"/>");
      expectContains(out.str(), "skipped=\"2\"");
    });

    cest::it("adds TODO to the summary line only when there are some", []() {
      cest::expect(cest::reporters::SummaryReporter::format(
                       1, 0, 0, 2, std::chrono::milliseconds(1500)))
          .toBe(std::string("PASS 1 FAIL 0 SKIP 0 TODO 2 DURATION 1.500s"));
      cest::expect(cest::reporters::SummaryReporter::format(
                       1, 0, 0, std::chrono::milliseconds(1500)))
          .toBe(std::string("PASS 1 FAIL 0 SKIP 0 DURATION 1.500s"));
    });

    cest::it("is counted apart in the console summary", []() {
      cest::reporters::ConsoleReporter r;
      const auto root = makeSuite("", true, "d.cpp");
      const std::string out = captureCout([&]() {
        r.onRunStart(0, true);
        r.onSuiteStart(root, 0);
        r.onTestTodo(makeTest("later"));
        r.onTestPass(makeTest("now"), milliseconds(1));
        r.onSuiteEnd(root, 0);
        r.onRunEnd(1, 0, 0);
      });
      expectContains(out, "todo later");
      expectContains(out, "1 todo");
      expectContains(out, "2 total");
    });
  });
}

TEST_SUITE("ConsoleReporter durations") {
  cest::describe("duration display", []() {
    cest::it("shows the duration of every test", []() {
      cest::reporters::ConsoleReporter r;
      expectContains(consoleFor(r, milliseconds(12)), std::string("(12 ms)"));
    });

    cest::it("shows sub-millisecond tests as <1 ms", []() {
      cest::reporters::ConsoleReporter r;
      expectContains(consoleFor(r, std::chrono::microseconds(200)),
                     std::string("(<1 ms)"));
    });

    cest::it("uses yellow only above the slow threshold", []() {
      cest::reporters::ConsoleReporter slow;
      slow.setSlowThreshold(milliseconds(10));
      expectContains(consoleFor(slow, milliseconds(50)),
                     std::string(cest::utils::yellow()) + "(50 ms)");

      cest::reporters::ConsoleReporter fast;
      fast.setSlowThreshold(milliseconds(100));
      expectContains(consoleFor(fast, milliseconds(50)),
                     std::string(cest::utils::gray()) + "(50 ms)");
    });

    cest::it("does not highlight anything when the threshold is 0", []() {
      cest::reporters::ConsoleReporter r;
      expectContains(consoleFor(r, milliseconds(5000)),
                     std::string(cest::utils::gray()) + "(5000 ms)");
    });
  });
}

TEST_SUITE("SummaryReporter and test paths") {
  cest::describe("SummaryReporter", []() {
    cest::it("formats PASS, FAIL, SKIP and DURATION on one line", []() {
      cest::expect(cest::reporters::SummaryReporter::format(
                       42, 0, 3, std::chrono::milliseconds(1400)))
          .toBe(std::string("PASS 42 FAIL 0 SKIP 3 DURATION 1.400s"));
    });

    cest::it("prints nothing but the summary line", []() {
      std::ostringstream out;
      cest::reporters::SummaryReporter r(out);
      const auto root = makeSuite("", true, "a.cpp");
      r.onRunStart(0, true);
      r.onSuiteStart(root, 0);
      r.onTestPass(makeTest("t"), milliseconds(1));
      r.onTestFail(makeTest("u"), "boom", milliseconds(1));
      r.onSuiteEnd(root, 0);
      r.onRunEnd(1, 1, 0);

      const std::string text = out.str();
      cest::expect(text.rfind("PASS 1 FAIL 1 SKIP 0 DURATION ", 0)).toBe(0u);
      cest::expect(std::count(text.begin(), text.end(), '\n')).toBe(1);
    });
  });

  cest::describe("joinTestPath", []() {
    cest::it("joins with a dot", []() {
      cest::expect(cest::utils::joinTestPath("outer.inner", "test"))
          .toBe(std::string("outer.inner.test"));
    });

    cest::it("ignores an empty prefix or name", []() {
      cest::expect(cest::utils::joinTestPath("", "test"))
          .toBe(std::string("test"));
      cest::expect(cest::utils::joinTestPath("outer", ""))
          .toBe(std::string("outer"));
    });
  });
}
