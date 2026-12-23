// The github, json and tap reporters, fed the events the Runner sends. The
// command-line side (--reporter=..., --isolate, -j) is checked by
// test_reporters_fixture.cpp.
#include "cest/core.hpp"

#include <chrono>
#include <sstream>
#include <string>

namespace {

using std::chrono::milliseconds;
using Status = cest::reporters::RecordReporter::Status;

cest::utils::Suite suiteNamed(const std::string &name, bool root = false,
                              const std::string &file = "") {
  cest::utils::Suite s;
  s.Name = name;
  s.File = file;
  s.IsTestSuiteRoot = root;
  return s;
}

cest::utils::TestCase testNamed(const std::string &name) {
  cest::utils::TestCase t;
  t.Name = name;
  return t;
}

/// One file "/w/tests/a.cpp" with describe "math": a pass, a failure at
/// line 12, a skipped test, a todo, a crash, a flaky pass and a hook error.
void feed(cest::reporters::IReporter &r) {
  const auto root = suiteNamed("", true, "/w/tests/a.cpp");
  const auto math = suiteNamed("math");
  r.onRunStart(42, true);
  r.onRandomSeed(42);
  r.onSuiteStart(root, 0);
  r.onSuiteStart(math, 0);
  r.onTestPass(testNamed("adds"), milliseconds(2));
  r.onTestFail(testNamed("divides"),
               "expect(1).toBe(2)\n  info: x := 3\nat /w/tests/a.cpp:12",
               milliseconds(1));
  r.onTestSkip(testNamed("later"));
  r.onTestTodo(testNamed("roots"));
  r.onTestCrash(testNamed("segfaults"), "SIGSEGV (segmentation fault)",
                milliseconds(0));
  r.onTestRetried(testNamed("wobbles"), 2, "expect(0).toBe(1)");
  r.onTestPass(testNamed("wobbles"), milliseconds(3));
  r.onHookError(math, "afterAll", "boom, 100%");
  r.onSuiteEnd(math, 0);
  r.onSuiteEnd(root, 0);
  r.onRunEnd(2, 2, 1);
}

/// The JSON report without its run-time dependent "durationMs" total.
std::string withoutTotalDuration(std::string json) {
  const auto at = json.find("  \"durationMs\": ");
  return json.erase(at, json.find('\n', at) - at + 1);
}

} // namespace

TEST_SUITE("record reporters") {
  cest::describe("RecordReporter::splitLocation", []() {
    cest::it("cuts a trailing at line", []() {
      const auto [text, where] = cest::reporters::RecordReporter::splitLocation(
          "expect(1).toBe(2)\nat C:/a b/x.cpp:7");
      cest::expect(text).toBe(std::string("expect(1).toBe(2)"));
      cest::expect(where.has_value()).toBe(true);
      cest::expect(where->File).toBe(std::string("C:/a b/x.cpp"));
      cest::expect(where->Line).toBe(7L);
    });

    cest::it("keeps the text when there is no location", []() {
      const auto [text, where] =
          cest::reporters::RecordReporter::splitLocation("threw: at 3:x");
      cest::expect(text).toBe(std::string("threw: at 3:x"));
      cest::expect(where.has_value()).toBe(false);
    });

    cest::it("uses the last location of a soft failure list", []() {
      const std::string message = "2 assertions failed\n  1) a\n     at f.cpp:1"
                                  "\n  2) b\n     at f.cpp:2";
      const auto [text, where] =
          cest::reporters::RecordReporter::splitLocation(message);
      cest::expect(where->Line).toBe(2L);
      cest::expect(text).toBe(
          std::string("2 assertions failed\n  1) a\n     at f.cpp:1\n  2) b"));
    });
  });

  cest::describe("github", []() {
    cest::it("escapes data and properties", []() {
      using cest::reporters::GitHubReporter;
      cest::expect(GitHubReporter::escapeData("50%\r\nb: c, d"))
          .toBe(std::string("50%25%0D%0Ab: c, d"));
      cest::expect(GitHubReporter::escapeProperty("a: b, c"))
          .toBe(std::string("a%3A b%2C c"));
    });

    cest::it("makes files relative to the workspace", []() {
      using cest::reporters::GitHubReporter;
      cest::expect(GitHubReporter::relativeTo("/w/tests/a.cpp", "/w/"))
          .toBe(std::string("tests/a.cpp"));
      cest::expect(GitHubReporter::relativeTo("C:\\w\\a.cpp", "C:/w"))
          .toBe(std::string("a.cpp"));
      cest::expect(GitHubReporter::relativeTo("/ww/a.cpp", "/w"))
          .toBe(std::string("/ww/a.cpp"));
    });

    cest::it("writes one ::error per failure, crash and hook error", []() {
      std::ostringstream out;
      cest::reporters::GitHubReporter r(out);
      r.setWorkspace("/w");
      feed(r);
      cest::expect(out.str()).toBe(std::string(
          "::error file=tests/a.cpp,line=12,title=math.divides::expect(1)."
          "toBe(2)%0A  info: x := 3\n"
          "::error file=tests/a.cpp,title=math.segfaults::crashed: SIGSEGV "
          "(segmentation fault)\n"
          "::error file=tests/a.cpp,title=math.afterAll::afterAll threw: "
          "boom, 100%25\n"));
    });

    cest::it("writes nothing when everything passed", []() {
      std::ostringstream out;
      cest::reporters::GitHubReporter r(out);
      r.onRunStart(0, true);
      r.onTestPass(testNamed("fine"), milliseconds(1));
      r.onRunEnd(1, 0, 0);
      cest::expect(out.str()).toBe(std::string());
    });
  });

  cest::describe("json", []() {
    cest::it("writes the documented schema", []() {
      std::ostringstream out;
      cest::reporters::JsonReporter r(out);
      feed(r);
      const std::string Prefix = "    {\"path\": \"math.";
      const std::string File = "\"file\": \"/w/tests/a.cpp\", ";
      cest::expect(withoutTotalDuration(out.str()))
          .toBe(
              "{\n  \"version\": 1,\n  \"success\": false,\n  \"seed\": 42,\n"
              "  \"totals\": {\"passed\": 2, \"failed\": 2, \"skipped\": 1, "
              "\"todo\": 1, \"total\": 6},\n  \"tests\": [\n" +
              Prefix + "adds\", " + File +
              "\"status\": \"passed\", \"durationMs\": 2.000, \"attempts\": 1, "
              "\"message\": null, \"location\": null},\n" +
              Prefix + "divides\", " + File +
              "\"status\": \"failed\", \"durationMs\": 1.000, \"attempts\": 1, "
              "\"message\": \"expect(1).toBe(2)\\n  info: x := 3\", "
              "\"location\": {\"file\": \"/w/tests/a.cpp\", \"line\": 12}},\n" +
              Prefix + "later\", " + File +
              "\"status\": \"skipped\", \"durationMs\": 0.000, \"attempts\": "
              "1, "
              "\"message\": null, \"location\": null},\n" +
              Prefix + "roots\", " + File +
              "\"status\": \"todo\", \"durationMs\": 0.000, \"attempts\": 1, "
              "\"message\": null, \"location\": null},\n" +
              Prefix + "segfaults\", " + File +
              "\"status\": \"crashed\", \"durationMs\": 0.000, \"attempts\": "
              "1, \"message\": \"crashed: SIGSEGV (segmentation fault)\", "
              "\"location\": null},\n" +
              Prefix + "wobbles\", " + File +
              "\"status\": \"passed\", \"durationMs\": 3.000, \"attempts\": 2, "
              "\"message\": null, \"location\": null}\n"
              "  ],\n  \"hookErrors\": [\n" +
              Prefix + "afterAll\", " + File +
              "\"status\": \"hookError\", \"durationMs\": 0.000, "
              "\"attempts\": 1, \"message\": \"afterAll threw: boom, 100%\", "
              "\"location\": null}\n  ],\n  \"benchmarks\": []\n}\n");
    });

    cest::it("writes the benchmarks", []() {
      std::ostringstream out;
      cest::reporters::JsonReporter r(out);
      r.onRunStart(0, true);
      cest::utils::BenchmarkResult measured;
      measured.Name = "sort \"10k\"";
      measured.TestPath = "s.t";
      measured.Samples = 5;
      measured.Iterations = 2;
      measured.MeanNs = 1.5;
      measured.StdDevNs = 0.25;
      measured.MinNs = 1;
      measured.MedianNs = 1.5;
      cest::utils::BenchmarkResult skipped;
      skipped.Name = "later";
      skipped.TestPath = "s.u";
      skipped.Skipped = true;
      r.onBenchmark(measured);
      r.onBenchmark(skipped);
      r.onRunEnd(0, 0, 0);
      const std::string text = out.str();
      cest::expect(text.substr(text.find("  \"benchmarks\"")))
          .toBe(std::string(
              "  \"benchmarks\": [\n    {\"name\": \"sort \\\"10k\\\"\", "
              "\"test\": "
              "\"s.t\", \"skipped\": false, \"samples\": 5, \"iterations\": 2, "
              "\"meanNs\": 1.500, \"stdDevNs\": 0.250, \"minNs\": 1.000, "
              "\"medianNs\": 1.500},\n    {\"name\": \"later\", \"test\": "
              "\"s.u\", "
              "\"skipped\": true}\n  ]\n}\n"));
    });

    cest::it("has a null seed and empty lists for an empty run", []() {
      std::ostringstream out;
      cest::reporters::JsonReporter r(out);
      r.onRunStart(0, true);
      r.onRunEnd(0, 0, 0);
      cest::expect(withoutTotalDuration(out.str()))
          .toBe(std::string("{\n  \"version\": 1,\n  \"success\": true,\n"
                            "  \"seed\": null,\n  \"totals\": {\"passed\": 0, "
                            "\"failed\": 0, \"skipped\": 0, \"todo\": 0, "
                            "\"total\": 0},\n  \"tests\": [],\n"
                            "  \"hookErrors\": [],\n"
                            "  \"benchmarks\": []\n}\n"));
    });

    cest::it("names every status", []() {
      using cest::reporters::JsonReporter;
      cest::expect(std::string(JsonReporter::statusName(Status::HookError)))
          .toBe(std::string("hookError"));
    });
  });

  cest::describe("tap", []() {
    cest::it("writes TAP version 14", []() {
      std::ostringstream out;
      cest::reporters::TapReporter r(out);
      feed(r);
      cest::expect(out.str()).toBe(std::string(
          "TAP version 14\n1..7\n"
          "ok 1 - math.adds\n"
          "not ok 2 - math.divides\n"
          "  ---\n  message: |-\n    expect(1).toBe(2)\n      info: x := 3\n"
          "  severity: fail\n  at:\n    file: \"/w/tests/a.cpp\"\n"
          "    line: 12\n  ...\n"
          "ok 3 - math.later # SKIP\n"
          "not ok 4 - math.roots # TODO\n"
          "not ok 5 - math.segfaults\n"
          "  ---\n  message: |-\n    crashed: SIGSEGV (segmentation fault)\n"
          "  severity: crashed\n  ...\n"
          "ok 6 - math.wobbles\n"
          "not ok 7 - math.afterAll\n"
          "  ---\n  message: |-\n    afterAll threw: boom, 100%\n"
          "  severity: fail\n  ...\n"));
    });

    cest::it("escapes # and \\ in descriptions", []() {
      cest::expect(
          cest::reporters::TapReporter::escapeDescription("a # b \\ c\nd"))
          .toBe(std::string("a \\# b \\\\ c d"));
    });
  });
}
