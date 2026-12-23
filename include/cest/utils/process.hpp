#ifndef CEST_UTILS_PROCESS_HPP
#define CEST_UTILS_PROCESS_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/utils/process.hpp
 * @brief Runs a program, capture its output and tell how it ended. Used by
 * `--isolate` to run each test in a child process.
 */

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#include "cest/utils/windows.hpp"
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__FreeBSD__)
#include <sys/sysctl.h>
#endif
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

namespace cest {
namespace utils {

/// @brief How a child process ended.
struct ProcessResult {
  bool Started = false; ///< False when the program could not be run.
  int ExitCode = 0;     ///< Exit code, when it exited normally.
  bool Crashed = false; ///< Killed by a signal, or a Windows exception.
  std::string Crash;    ///< "SIGSEGV", "access violation (0xC0000005)", ...
  std::string Output;   ///< Standard output and standard error, merged.
};

/// @brief The name of a POSIX signal.
/// @param signal The signal number.
/// @return E.g. "SIGSEGV", or "signal N" for an unknown one.
inline std::string signalName(int signal) {
#if defined(_WIN32)
  switch (signal) {
  case 2:
    return "SIGINT";
  case 4:
    return "SIGILL";
  case 8:
    return "SIGFPE";
  case 11:
    return "SIGSEGV";
  case 15:
    return "SIGTERM";
  case 22:
    return "SIGABRT";
  default:
    break;
  }
#else
  switch (signal) {
  case SIGSEGV:
    return "SIGSEGV";
  case SIGABRT:
    return "SIGABRT";
  case SIGFPE:
    return "SIGFPE";
  case SIGILL:
    return "SIGILL";
  case SIGBUS:
    return "SIGBUS";
  case SIGKILL:
    return "SIGKILL";
  case SIGTERM:
    return "SIGTERM";
  case SIGINT:
    return "SIGINT";
  default:
    break;
  }
#endif
  return "signal " + std::to_string(signal);
}

#if defined(_WIN32)

/// @brief A readable name for a Windows exception code.
/// @param code The exception code.
/// @return E.g. "access violation (0xC0000005)", or the code in hex.
inline std::string exceptionName(std::uint32_t code) {
  const char *name = nullptr;
  switch (code) {
  case 0xC0000005u:
    name = "access violation";
    break;
  case 0xC00000FDu:
    name = "stack overflow";
    break;
  case 0xC0000094u:
    name = "integer division by zero";
    break;
  case 0xC000001Du:
    name = "illegal instruction";
    break;
  case 0xC0000409u:
    name = "stack buffer overrun / fast fail";
    break;
  case 0xC0000374u:
    name = "heap corruption";
    break;
  case 0x80000003u:
    name = "breakpoint";
    break;
  default:
    break;
  }
  char hex[16];
  static const char digits[] = "0123456789ABCDEF";
  hex[0] = '0';
  hex[1] = 'x';
  for (int i = 0; i < 8; ++i)
    hex[2 + i] = digits[(code >> (28 - 4 * i)) & 0xF];
  hex[10] = '\0';
  return name ? std::string(name) + " (" + hex + ")" : std::string(hex);
}

/// @brief Whether an exit code is really an NTSTATUS error (0xC.......),
/// which means the process died of an exception.
/// @param code The exit code.
/// @return True for an error status or a breakpoint.
inline bool isExceptionCode(std::uint32_t code) {
  return (code & 0xF0000000u) == 0xC0000000u || code == 0x80000003u;
}

/// @brief UTF-8 to UTF-16, for the Win32 API.
/// @param text UTF-8 text.
/// @return The same text in UTF-16.
inline std::wstring widen(const std::string &text) {
  if (text.empty())
    return std::wstring();
  const int size = ::MultiByteToWideChar(
      CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring out(static_cast<std::size_t>(size), L'\0');
  ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), size);
  return out;
}

/// @brief UTF-16 to UTF-8.
/// @param text UTF-16 text.
/// @return The same text in UTF-8.
inline std::string narrow(const std::wstring &text) {
  if (text.empty())
    return std::string();
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0, nullptr, nullptr);
  std::string out(static_cast<std::size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), size, nullptr, nullptr);
  return out;
}

/// @brief Quotes one argument so that the C runtime's argv splitting gives
/// it back unchanged (the inverse of cli::detail::splitCommandLine).
/// @param arg The argument.
/// @return It quoted and escaped for a command line.
inline std::wstring quoteArgument(const std::wstring &arg) {
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos)
    return arg;
  std::wstring out = L"\"";
  std::size_t backslashes = 0;
  for (const wchar_t c : arg) {
    if (c == L'\\') {
      ++backslashes;
      continue;
    }
    if (c == L'"') {
      // Double the backslashes before a quote, then escape the quote.
      out.append(backslashes * 2 + 1, L'\\');
      out += L'"';
    } else {
      out.append(backslashes, L'\\');
      out += c;
    }
    backslashes = 0;
  }
  // Double the trailing backslashes: they precede the closing quote.
  out.append(backslashes * 2, L'\\');
  out += L'"';
  return out;
}

#endif // _WIN32

/// @brief The path of the running executable.
/// @return The path, or an empty string when it cannot be found.
inline std::string currentExecutable() {
#if defined(_WIN32)
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n = ::GetModuleFileNameW(nullptr, path.data(),
                                         static_cast<DWORD>(path.size()));
    if (n == 0)
      return std::string();
    if (n < path.size()) {
      path.resize(n);
      return narrow(path);
    }
    path.resize(path.size() * 2);
  }
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  ::_NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (::_NSGetExecutablePath(path.data(), &size) != 0)
    return std::string();
  path.resize(std::strlen(path.c_str()));
  return path;
#elif defined(__FreeBSD__)
  // No /proc by default: ask the kernel for this process's path.
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
  std::size_t size = 0;
  if (::sysctl(mib, 4, nullptr, &size, nullptr, 0) != 0 || size == 0)
    return std::string();
  std::string path(size, '\0');
  if (::sysctl(mib, 4, path.data(), &size, nullptr, 0) != 0)
    return std::string();
  path.resize(std::strlen(path.c_str()));
  return path;
#else
  std::string path(4096, '\0');
  const ssize_t n = ::readlink("/proc/self/exe", path.data(), path.size());
  if (n <= 0)
    return std::string();
  path.resize(static_cast<std::size_t>(n));
  return path;
#endif
}

namespace detail {

/// @brief Held while a child is created. A child inherits the pipe ends that
/// exist while it is created; with this held, those are only its own, so
/// that another thread's pipe reaches end-of-file when its own child ends.
/// @return The process-wide mutex.
inline std::mutex &spawnMutex() {
  static std::mutex mutex;
  return mutex;
}

} // namespace detail

/// Run `program` with `args` (argv[1...]), wait for it, and return how it
/// ended with its merged output. The child inherits the environment and
/// the working directory. When `input` is not empty, it is the child's
/// standard input (then end-of-file); otherwise the child inherits ours.
/// Several threads can run children at the same time.
///
/// @param program The executable to run.
/// @param args Its arguments, without argv[0].
/// @param input Text for its standard input, or empty to inherit ours.
/// @return How it ended, and what it printed.
inline ProcessResult runProcess(const std::string &program,
                                const std::vector<std::string> &args,
                                const std::string &input = std::string()) {
  ProcessResult result;
  const bool hasInput = !input.empty();
#if defined(_WIN32)
  SECURITY_ATTRIBUTES security{};
  security.nLength = sizeof(security);
  security.bInheritHandle = TRUE;
  HANDLE readEnd = nullptr;
  HANDLE writeEnd = nullptr;
  HANDLE inputRead = nullptr;
  HANDLE inputWrite = nullptr;

  std::wstring commandLine = quoteArgument(widen(program));
  for (const auto &arg : args)
    commandLine += L" " + quoteArgument(widen(arg));
  const std::wstring application = widen(program);

  PROCESS_INFORMATION process{};
  {
    std::lock_guard<std::mutex> lock(detail::spawnMutex());
    if (!::CreatePipe(&readEnd, &writeEnd, &security, 0))
      return result;
    ::SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
    if (hasInput) {
      if (!::CreatePipe(&inputRead, &inputWrite, &security, 0)) {
        ::CloseHandle(readEnd);
        ::CloseHandle(writeEnd);
        return result;
      }
      ::SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    }

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = hasInput ? inputRead : ::GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = writeEnd;
    startup.hStdError = writeEnd;
    const BOOL started = ::CreateProcessW(
        application.c_str(), commandLine.data(), nullptr, nullptr, TRUE, 0,
        nullptr, nullptr, &startup, &process);
    ::CloseHandle(writeEnd);
    if (hasInput)
      ::CloseHandle(inputRead);
    if (!started) {
      ::CloseHandle(readEnd);
      if (hasInput)
        ::CloseHandle(inputWrite);
      return result;
    }
  }
  result.Started = true;

  if (hasInput) {
    // The child reads its input before it writes much, so this cannot
    // block for long; a child that ends first makes WriteFile fail.
    std::size_t sent = 0;
    while (sent < input.size()) {
      DWORD written = 0;
      if (!::WriteFile(inputWrite, input.data() + sent,
                       static_cast<DWORD>(input.size() - sent), &written,
                       nullptr) ||
          written == 0)
        break;
      sent += written;
    }
    ::CloseHandle(inputWrite);
  }

  char buffer[4096];
  DWORD read = 0;
  while (::ReadFile(readEnd, buffer, sizeof(buffer), &read, nullptr) &&
         read > 0)
    result.Output.append(buffer, read);
  ::CloseHandle(readEnd);

  ::WaitForSingleObject(process.hProcess, INFINITE);
  DWORD code = 0;
  ::GetExitCodeProcess(process.hProcess, &code);
  ::CloseHandle(process.hThread);
  ::CloseHandle(process.hProcess);
  if (isExceptionCode(code)) {
    result.Crashed = true;
    result.Crash = exceptionName(code);
  } else {
    result.ExitCode = static_cast<int>(code);
  }
  return result;
#else
  std::vector<char *> argv;
  argv.push_back(const_cast<char *>(program.c_str()));
  for (const auto &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));
  argv.push_back(nullptr);

  int pipeEnds[2] = {-1, -1};
  int inputEnds[2] = {-1, -1};
  pid_t pid = -1;
  {
    std::lock_guard<std::mutex> lock(detail::spawnMutex());
    if (::pipe(pipeEnds) != 0)
      return result;
    if (hasInput && ::pipe(inputEnds) != 0) {
      ::close(pipeEnds[0]);
      ::close(pipeEnds[1]);
      return result;
    }
    // Our ends must not leak into children that another thread starts
    // later (dup2 clears the flag on the child's 0, 1 and 2).
    ::fcntl(pipeEnds[0], F_SETFD, FD_CLOEXEC);
    ::fcntl(pipeEnds[1], F_SETFD, FD_CLOEXEC);
    if (hasInput) {
      ::fcntl(inputEnds[0], F_SETFD, FD_CLOEXEC);
      ::fcntl(inputEnds[1], F_SETFD, FD_CLOEXEC);
    }

    pid = ::fork();
    if (pid == 0) {
      if (hasInput)
        ::dup2(inputEnds[0], 0);
      ::dup2(pipeEnds[1], 1);
      ::dup2(pipeEnds[1], 2);
      ::execv(program.c_str(), argv.data());
      ::_exit(127);
    }
    ::close(pipeEnds[1]);
    if (hasInput)
      ::close(inputEnds[0]);
    if (pid < 0) {
      ::close(pipeEnds[0]);
      if (hasInput)
        ::close(inputEnds[1]);
      return result;
    }
  }
  result.Started = true;

  if (hasInput) {
    // A child that ends before reading its input would raise SIGPIPE here:
    // block it for this thread, and discard it if it was raised.
    sigset_t pipeSignal;
    sigset_t previous;
    sigemptyset(&pipeSignal);
    sigaddset(&pipeSignal, SIGPIPE);
    ::pthread_sigmask(SIG_BLOCK, &pipeSignal, &previous);
    std::size_t sent = 0;
    bool broken = false;
    while (sent < input.size()) {
      const ssize_t n =
          ::write(inputEnds[1], input.data() + sent, input.size() - sent);
      if (n > 0) {
        sent += static_cast<std::size_t>(n);
        continue;
      }
      if (n < 0 && errno == EINTR)
        continue;
      broken = n < 0 && errno == EPIPE;
      break;
    }
    ::close(inputEnds[1]);
    if (broken) {
      sigset_t pending;
      sigemptyset(&pending);
      if (::sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE)) {
        int signal = 0;
        ::sigwait(&pipeSignal, &signal);
      }
    }
    ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
  }

  char buffer[4096];
  for (;;) {
    const ssize_t n = ::read(pipeEnds[0], buffer, sizeof(buffer));
    if (n > 0) {
      result.Output.append(buffer, static_cast<std::size_t>(n));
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
  if (WIFSIGNALED(status)) {
    result.Crashed = true;
    result.Crash = signalName(WTERMSIG(status));
  } else if (WIFEXITED(status)) {
    result.ExitCode = WEXITSTATUS(status);
  }
  return result;
#endif
}

} // namespace utils
} // namespace cest

#endif // CEST_UTILS_PROCESS_HPP
