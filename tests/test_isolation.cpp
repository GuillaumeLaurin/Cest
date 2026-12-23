// The pieces behind crash reporting and --isolate: the result lines an
// isolated child writes, Windows argument quoting, and the new options. The
// end-to-end checks are the crash_* CTest tests.
#include "cest/core.hpp"

#include <algorithm>
#include <chrono>
#include <initializer_list>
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

TEST_SUITE("isolation") {
  cest::describe("options", []() {
    cest::it("reads --isolate", []() {
      cest::expect(parseArgs({"--isolate"}).Isolate).toBe(true);
      cest::expect(parseArgs({}).Isolate).toBe(false);
    });

    cest::it("documents exit code 4", []() {
      cest::expect(std::string(cest::cli::usage()).find("4 a test crashed") !=
                   std::string::npos)
          .toBe(true);
      cest::expect(int(cest::Runner::ExitCrashed)).toBe(4);
    });
  });

  cest::describe("-j", []() {
    cest::it("reads the number of jobs in every form", []() {
      cest::expect(parseArgs({}).Jobs).toBe(1LL);
      cest::expect(parseArgs({"-j", "4"}).Jobs).toBe(4LL);
      cest::expect(parseArgs({"-j8"}).Jobs).toBe(8LL);
      cest::expect(parseArgs({"--jobs=3"}).Jobs).toBe(3LL);
      cest::expect(parseArgs({"--jobs", "2"}).Jobs).toBe(2LL);
      cest::expect(parseArgs({"-j0"}).Jobs).toBe(0LL);
    });

    cest::it("rejects a missing or non-numeric value", []() {
      cest::expect(parseArgs({"-j"}).Error.empty()).toBe(false);
      cest::expect(parseArgs({"-jx"}).Error.empty()).toBe(false);
      cest::expect(parseArgs({"--jobs=-1"}).Error.empty()).toBe(false);
    });

    cest::it("marks a worker as an isolated child", []() {
      const auto opts = parseArgs({"--cest-worker"});
      cest::expect(opts.Worker).toBe(true);
      cest::expect(opts.IsolatedChild).toBe(true);
    });
  });

  cest::describe("worker output", []() {
    using cest::detail::childMarker;

    cest::it("is cut at each test", []() {
      const std::string output = "static init\n" + childMarker("begin", "a.x") +
                                 "x says hi\n" + childMarker("passed") +
                                 childMarker("begin", "a.y") +
                                 childMarker("failed", "nope");
      const auto split = cest::detail::splitWorkerOutput(output);
      cest::expect(split.Tests.size()).toBe(std::size_t{2});
      cest::expect(split.Tests[0].first).toBe(std::string("a.x"));
      const auto x = cest::detail::parseChildOutput(split.Tests[0].second);
      cest::expect(x.Status).toBe(std::string("passed"));
      cest::expect(x.Output).toBe(std::string("static init\nx says hi\n"));
      const auto y = cest::detail::parseChildOutput(split.Tests[1].second);
      cest::expect(y.Message).toBe(std::string("nope"));
    });

    cest::it("gives before-hook errors to the next test", []() {
      const std::string output =
          childMarker("begin", "a.x") + childMarker("passed") +
          childMarker("hook", "afterAll late") +
          childMarker("hook", "beforeAll early") + childMarker("begin", "b.y") +
          childMarker("passed") + childMarker("hook", "beforeAll crashed: X");
      const auto split = cest::detail::splitWorkerOutput(output);
      const auto x = cest::detail::parseChildOutput(split.Tests[0].second);
      const auto y = cest::detail::parseChildOutput(split.Tests[1].second);
      cest::expect(x.HookErrors.size()).toBe(std::size_t{1});
      cest::expect(x.HookErrors[0].first).toBe(std::string("afterAll"));
      cest::expect(y.HookErrors.size()).toBe(std::size_t{1});
      cest::expect(y.HookErrors[0].first).toBe(std::string("beforeAll"));
      const auto rest = cest::detail::parseChildOutput(split.Trailing);
      cest::expect(rest.HookErrors.size()).toBe(std::size_t{1});
      cest::expect(rest.HookErrors[0].second).toBe(std::string("crashed: X"));
    });

    cest::it("reads the test's own duration", []() {
      const auto report = cest::detail::parseChildOutput(
          childMarker("time", "1500") + childMarker("passed"));
      cest::expect(report.DurationNs).toBe(1500LL);
      cest::expect(cest::detail::parseChildOutput("").DurationNs).toBe(-1LL);
    });
  });

  cest::describe("--cest-death-child", []() {
    cest::it("reads the index of the death expectation", []() {
      cest::expect(parseArgs({"--cest-death-child=3"}).DeathChild).toBe(3LL);
      cest::expect(parseArgs({}).DeathChild).toBe(0LL);
      cest::expect(parseArgs({"--cest-death-child=0"}).Error.empty())
          .toBe(false);
    });
  });

  cest::describe("--timeout", []() {
    cest::it("reads a number of milliseconds", []() {
      cest::expect(parseArgs({"--timeout=250"}).TimeoutMs).toBe(250LL);
      cest::expect(parseArgs({}).TimeoutMs).toBe(0LL);
    });

    cest::it("rejects zero and non-numbers", []() {
      for (const char *bad :
           {"--timeout=0", "--timeout=abc", "--timeout=", "--timeout=-5"}) {
        cest::expect(parseArgs({bad}).Error.find("'--timeout' expects") !=
                     std::string::npos)
            .toBe(true);
      }
    });

    cest::it("is off in TestOptions by default", []() {
      cest::expect(cest::TestOptions{}.Timeout.count()).toBe(0LL);
    });
  });

  cest::describe("child result lines", []() {
    cest::it("round-trip messages with newlines and backslashes", []() {
      const std::string message = "expect(1).toBe(2)\n  at a\\b.cpp:3\r";
      const auto report = cest::detail::parseChildOutput(
          cest::detail::childMarker("failed", message));
      cest::expect(report.Status).toBe(std::string("failed"));
      cest::expect(report.Message).toBe(message);
      cest::expect(report.Output).toBe(std::string());
    });

    cest::it("keep the other output apart", []() {
      const auto report = cest::detail::parseChildOutput(
          "hello\r\n" + cest::detail::childMarker("passed") + "bye\n");
      cest::expect(report.Status).toBe(std::string("passed"));
      cest::expect(report.Output).toBe(std::string("hello\nbye\n"));
    });

    cest::it("collect hook errors", []() {
      const auto report = cest::detail::parseChildOutput(
          cest::detail::childMarker("hook", "afterAll boom") +
          cest::detail::childMarker("passed"));
      cest::expect(report.HookErrors.size()).toBe(std::size_t(1));
      cest::expect(report.HookErrors[0].first).toBe(std::string("afterAll"));
      cest::expect(report.HookErrors[0].second).toBe(std::string("boom"));
    });

    cest::it("let a crash win over an earlier pass", []() {
      const auto report = cest::detail::parseChildOutput(
          cest::detail::childMarker("passed") +
          cest::detail::childMarker("crashed", "SIGSEGV"));
      cest::expect(report.Status).toBe(std::string("crashed"));
      cest::expect(report.Message).toBe(std::string("SIGSEGV"));
    });

    cest::it("report nothing for a child that printed no result", []() {
      cest::expect(cest::detail::parseChildOutput("just text\n").Status)
          .toBe(std::string());
    });

    cest::it("indent the child's output under a failure", []() {
      cest::expect(cest::detail::childOutputSuffix("a\nb\n"))
          .toBe(
              std::string("\n  output of the isolated process:\n    a\n    b"));
      cest::expect(cest::detail::childOutputSuffix(" \n")).toBe(std::string());
    });
  });

  cest::describe("hook durations", []() {
    cest::it("go through a child's output and back", []() {
      const cest::reporters::HookTiming sent{
          "afterAll", "db.with \"quotes\"\nand a line", "dir/a.cpp",
          std::chrono::nanoseconds(1234567)};
      const auto report = cest::detail::parseChildOutput(
          cest::detail::childMarker("hooktime",
                                    cest::detail::encodeHookTiming(sent)) +
          cest::detail::childMarker("passed", ""));
      cest::expect(report.Status).toBe(std::string("passed"));
      cest::expect(report.HookTimes.size()).toBe(std::size_t{1});
      cest::reporters::HookTiming got;
      cest::expect(cest::detail::decodeHookTiming(report.HookTimes[0], got))
          .toBe(true);
      cest::expect(got.Hook).toBe(sent.Hook);
      cest::expect(got.Path).toBe(sent.Path);
      cest::expect(got.File).toBe(sent.File);
      cest::expect(got.Duration.count()).toBe(sent.Duration.count());
    });

    cest::it("reject a malformed payload", []() {
      cest::reporters::HookTiming got;
      for (const std::string &text : {std::string(), std::string("beforeAll"),
                                      std::string("beforeAll\x1f"
                                                  "12\x1f"
                                                  "a.cpp"),
                                      std::string("beforeAll\x1f"
                                                  "x\x1f"
                                                  "a.cpp\x1f"
                                                  "p"),
                                      std::string("beforeAll\x1f\x1f"
                                                  "a.cpp\x1f"
                                                  "p")})
        cest::expect(cest::detail::decodeHookTiming(text, got)).toBe(false);
    });
  });

  cest::describe("process names", []() {
    cest::it("name signals", []() {
      cest::expect(cest::utils::signalName(11)).toBe(std::string("SIGSEGV"));
    });

    cest::it("find the running executable", []() {
      cest::expect(cest::utils::currentExecutable().empty()).toBe(false);
    });
  });

#if defined(_WIN32)
  cest::describe("Windows argument quoting", []() {
    cest::it("gives back every argument through argv splitting", []() {
      const std::vector<std::wstring> args{
          L"plain",      L"with space",          L"quote\"inside",
          L"trailing\\", L"back\\\\slashes\\",   L"\\\"mixed\\\" \\",
          L"",           L"--exact=a.b (1) [x]", L"tab\there"};
      std::wstring line = L"prog.exe";
      for (const auto &a : args)
        line += L" " + cest::utils::quoteArgument(a);
      const auto split = cest::cli::detail::splitCommandLine(line.c_str());
      cest::expect(split.size()).toBe(args.size() + 1);
      for (std::size_t i = 0; i < args.size(); ++i)
        cest::expect(split[i + 1] == args[i]).toBe(true);
    });

    cest::it("names exceptions", []() {
      cest::expect(cest::utils::exceptionName(0xC0000005u))
          .toBe(std::string("access violation (0xC0000005)"));
      cest::expect(cest::utils::isExceptionCode(0xC0000005u)).toBe(true);
      cest::expect(cest::utils::isExceptionCode(1u)).toBe(false);
    });
  });
#endif
}
