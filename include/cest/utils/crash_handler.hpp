#ifndef CEST_UTILS_CRASH_HANDLER_HPP
#define CEST_UTILS_CRASH_HANDLER_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/utils/crash_handler.hpp
 * @brief Reports a crash (segmentation fault, abort, ...) instead of dying
 * silently. While a CrashHandler is installed, a fatal signal on POSIX, or
 * an unhandled structured exception or abort() on Windows, calls the
 * function given to it once, with the name of the crash, then ends the
 * process with ExitCode.
 *
 * The callback runs in a signal handler, after the program state was
 * corrupted: it should only print and flush what it has. That is not
 * async-signal-safe; it is a best effort, like other test frameworks do.
 */

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "cest/utils/coverage_flush.hpp"
#include "cest/utils/process.hpp"

#if defined(_WIN32)
#include "cest/utils/windows.hpp"
#else
#include <unistd.h>
#endif

namespace cest {
namespace utils {

/**
 * @brief Installs the crash handlers for its lifetime (RAII).
 *
 * Only one should exist at a time: they share one global state.
 */
class CrashHandler {
public:
  /// @brief Called once on a crash, with its name (e.g. "SIGSEGV
  /// (segmentation fault)") and the context given to the constructor.
  using Callback = void (*)(const std::string &crash, void *context);

  /// @brief Exit code of a process that crashed under a CrashHandler.
  static constexpr int ExitCode = 4;

  /**
   * @brief Installs the handlers.
   * @param callback Called once if the process crashes.
   * @param context Passed back to `callback` as is.
   */
  CrashHandler(Callback callback, void *context) {
    state().Function = callback;
    state().Context = context;
    state().Reported = false;
    install();
    hookExit();
  }

  /// @brief Restores the handlers that were installed before.
  ~CrashHandler() {
    uninstall();
    state().Function = nullptr;
    state().Context = nullptr;
  }

  CrashHandler(const CrashHandler &) = delete;
  CrashHandler &operator=(const CrashHandler &) = delete;

private:
  struct State {
    Callback Function = nullptr;
    void *Context = nullptr;
    volatile std::sig_atomic_t Reported = false;
    bool ExitHooked = false;
#if defined(_WIN32)
    LPTOP_LEVEL_EXCEPTION_FILTER PreviousFilter = nullptr;
    void (*PreviousAbort)(int) = nullptr;
    UINT PreviousErrorMode = 0;
#else
    struct sigaction Previous[5];
    stack_t PreviousStack{};
    bool HasStack = false;
    pid_t Process = 0;
#endif
  };

  static State &state() {
    static State s;
    return s;
  }

  /// Report once, then end the process.
  [[noreturn]] static void report(const std::string &crash) {
    State &s = state();
    if (!s.Reported && s.Function != nullptr) {
      s.Reported = true;
      s.Function(crash, s.Context);
    }
    std::fflush(stdout);
    std::fflush(stderr);
    ::cest::detail::flushCoverage();
#if defined(_WIN32)
    ::TerminateProcess(::GetCurrentProcess(), ExitCode);
#endif
    std::_Exit(ExitCode);
  }

  /// exit() called during a run would end it early with the caller's code,
  /// which may be 0.
  static void onExit() { reportExit("std::exit was called"); }

  static void reportExit(const char *what) {
    const State &s = state();
    if (s.Function == nullptr) {
      return;
    }
#if !defined(_WIN32)
    // A child forked by a test (or a death test) may exit as it likes.
    if (::getpid() != s.Process)
      return;
#endif
    report(what);
  }

  /// An atexit handler cannot be removed: register it once, and let it do
  /// nothing outside a run.
  static void hookExit() {
    State &s = state();
#if !defined(_WIN32)
    s.Process = ::getpid();
#endif
    if (s.ExitHooked)
      return;
    s.ExitHooked = true;
    std::atexit(&onExit);
#if !defined(__APPLE__)
    std::at_quick_exit([] { reportExit("std::quick_exit was called"); });
#endif
  }

#if defined(_WIN32)
  static LONG WINAPI onException(EXCEPTION_POINTERS *info) {
    const auto code =
        static_cast<std::uint32_t>(info->ExceptionRecord->ExceptionCode);
    report(exceptionName(code));
  }

  static void onAbort(int) { report("SIGABRT (abort)"); }

  void install() {
    State &s = state();
    // No "program has stopped working" dialog, no abort() message box.
    s.PreviousErrorMode =
        ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#endif
    s.PreviousFilter = ::SetUnhandledExceptionFilter(&onException);
    s.PreviousAbort = std::signal(SIGABRT, &onAbort);
  }

  void uninstall() {
    State &s = state();
    ::SetUnhandledExceptionFilter(s.PreviousFilter);
    std::signal(SIGABRT,
                s.PreviousAbort == SIG_ERR ? SIG_DFL : s.PreviousAbort);
    ::SetErrorMode(s.PreviousErrorMode);
  }
#else
  static constexpr int Signals[5] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS};

  static void onSignal(int signal) {
    std::string name = signalName(signal);
    switch (signal) {
    case SIGSEGV:
      name += " (segmentation fault)";
      break;
    case SIGABRT:
      name += " (abort)";
      break;
    case SIGFPE:
      name += " (arithmetic error)";
      break;
    case SIGILL:
      name += " (illegal instruction)";
      break;
    case SIGBUS:
      name += " (bus error)";
      break;
    default:
      break;
    }
    report(name);
  }

  void install() {
    State &s = state();
    // An alternate stack, so that a stack overflow can be reported too.
    static char altStack[64 * 1024];
    stack_t stack{};
    stack.ss_sp = altStack;
    stack.ss_size = sizeof(altStack);
    stack.ss_flags = 0;
    s.HasStack = ::sigaltstack(&stack, &s.PreviousStack) == 0;

    struct sigaction action{};
    action.sa_handler = &onSignal;
    sigemptyset(&action.sa_mask);
    // SA_RESETHAND: a crash inside the report itself ends the process.
    // glibc defines SA_RESETHAND as an unsigned constant.
    action.sa_flags = static_cast<int>(SA_ONSTACK | SA_RESETHAND);
    for (int i = 0; i < 5; ++i)
      ::sigaction(Signals[i], &action, &s.Previous[i]);
  }

  void uninstall() {
    State &s = state();
    for (int i = 0; i < 5; ++i)
      ::sigaction(Signals[i], &s.Previous[i], nullptr);
    if (s.HasStack)
      ::sigaltstack(&s.PreviousStack, nullptr);
  }
#endif
};

} // namespace utils
} // namespace cest

#endif // CEST_UTILS_CRASH_HANDLER_HPP
