#ifndef CEST_CORE_DEATH_TEST_HPP
#define CEST_CORE_DEATH_TEST_HPP

/**
 * @file cest/core/death_test.hpp
 * @brief Runs the callable of a death expectation (toAbort, toExit, ...) in a
 * child process: fork on POSIX, the test binary again on Windows. Defines the
 * functions that expect.hpp declares for its death matchers.
 */

#include "cest/core/child_protocol.hpp"
#include "cest/core/expect.hpp"
#include "cest/core/runner.hpp"
#include "cest/types.hpp"
#include "cest/utils/coverage_flush.hpp"
#include "cest/utils/process.hpp"
#include "cest/utils/windows.hpp"

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#if !defined(_WIN32)
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace cest {

namespace detail {

inline std::string describeDeath(const DeathResult &result) {
  std::string out;
  if (result.Returned)
    out = "the callable returned without ending the process";
  else if (result.Threw)
    out = "the callable threw: " + result.Detail;
  else if (result.Aborted)
    out = "the callable aborted";
  else if (result.Crashed)
    out = "the callable crashed: " + result.Detail;
  else if (result.Exited)
    out = "the callable exited with code " + std::to_string(result.ExitCode);
  else
    out = result.Detail;
  return out + childOutputSuffix(result.Output);
}

/// Fill `result` from what the child printed: its result lines, if any, and
/// the rest of its output.
/// @param output The child's standard output.
/// @param result Receives how the callable ended.
inline void readDeathOutput(const std::string &output, DeathResult &result) {
  const ChildReport report = parseChildOutput(output);
  result.Output = report.Output;
  if (report.Status == "returned") {
    result.Returned = true;
  } else if (report.Status == "threw") {
    result.Threw = true;
    result.Detail = report.Message;
  } else if (report.Status == "aborted") {
    result.Aborted = true;
  }
}

/// In the child: run the callable, and report how it ended if it did not
/// end the process itself.
/// @param callable The code expected to end the process.
[[noreturn]] inline void runDeathCallable(const Void &callable) {
  try {
    callable();
  } catch (const std::exception &e) {
    std::cout << childMarker("threw", e.what()) << std::flush;
    flushCoverage();
    std::_Exit(0);
  } catch (...) {
    std::cout << childMarker("threw", "unknown exception") << std::flush;
    flushCoverage();
    std::_Exit(0);
  }
  std::cout << childMarker("returned") << std::flush;
  flushCoverage();
  std::_Exit(0);
}

#if defined(_WIN32)
inline void onDeathChildAbort(int) {
  const std::string line = childMarker("aborted");
  std::fwrite(line.data(), 1, line.size(), stdout);
  std::fflush(stdout);
  flushCoverage();
  std::_Exit(3);
}
#endif

inline DeathResult runDeathTest(const Void &callable) {
  DeathResult result;
  Runner &runner = Runner::instance();
#if defined(_WIN32)
  // Windows has no fork: the parent runs the test binary again with
  // --exact=<test> --cest-death-child=<n>, and that child runs the test up
  // to its n-th death expectation, which it runs for real.
  if (runner.deathChildIndex() > 0) {
    if (runner.nextDeathIndex() != runner.deathChildIndex()) {
      result.Skipped = true;
      return result;
    }
    std::cout.flush();
    std::signal(SIGABRT, &onDeathChildAbort);
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    runDeathCallable(callable);
  }
  if (!runner.inTest()) {
    result.Detail = "death expectations only run inside a test";
    return result;
  }
  const long long index = runner.nextDeathIndex();
  const utils::ProcessResult child = utils::runProcess(
      runner.executable(),
      {"--exact=" + runner.currentTestPath(), "--no-random", "--no-cache",
       "--cest-death-child=" + std::to_string(index)});
  if (!child.Started) {
    result.Detail = "could not run '" + runner.executable() + "'";
    return result;
  }
  readDeathOutput(child.Output, result);
  if (result.Returned || result.Threw || result.Aborted)
    return result;
  if (child.Crashed) {
    result.Crashed = true;
    result.Detail = child.Crash;
  } else if (parseChildOutput(child.Output).Status.empty()) {
    result.Exited = true;
    result.ExitCode = child.ExitCode;
  } else {
    result.Detail = "the child process did not reach the expectation";
  }
  return result;
#else
  (void)runner;
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);
  int pipeEnds[2];
  if (::pipe(pipeEnds) != 0) {
    result.Detail = "pipe() failed";
    return result;
  }
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipeEnds[0]);
    ::close(pipeEnds[1]);
    result.Detail = "fork() failed";
    return result;
  }
  if (pid == 0) {
    ::dup2(pipeEnds[1], 1);
    ::dup2(pipeEnds[1], 2);
    ::close(pipeEnds[0]);
    ::close(pipeEnds[1]);
    // The crash report belongs to the parent: let signals end the child.
    for (const int fatal : {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS})
      std::signal(fatal, SIG_DFL);
    runDeathCallable(callable);
  }
  ::close(pipeEnds[1]);
  char buffer[4096];
  std::string output;
  for (;;) {
    const ssize_t n = ::read(pipeEnds[0], buffer, sizeof(buffer));
    if (n > 0) {
      output.append(buffer, static_cast<std::size_t>(n));
      continue;
    }
    if (n < 0 && errno == EINTR)
      continue;
    break;
  }
  ::close(pipeEnds[0]);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  readDeathOutput(output, result);
  if (result.Returned || result.Threw)
    return result;
  if (WIFSIGNALED(status)) {
    if (WTERMSIG(status) == SIGABRT) {
      result.Aborted = true;
    } else {
      result.Crashed = true;
      result.Detail = utils::signalName(WTERMSIG(status));
    }
  } else if (WIFEXITED(status)) {
    result.Exited = true;
    result.ExitCode = WEXITSTATUS(status);
  }
  return result;
#endif
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_DEATH_TEST_HPP
