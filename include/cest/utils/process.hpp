#ifndef CEST_UTILS_PROCESS_HPP
#define CEST_UTILS_PROCESS_HPP
// -*- C++ -*- Header-only

/**
 * @file include/cest/utils/process.hpp
 * Run a program, capture its output and tell how it ended. Used by
 * `--isolate` to run each test in a child process.
 */

#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#include "cest/utils/windows.hpp"
#else
#include <cerrno>
#include <csignal>
#include <cstring>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif
#endif

namespace cest {
namespace utils {

/// How a child process ended.
struct ProcessResult {
  bool Started = false; ///< False when the program could not be run.
  int ExitCode = 0;     ///< Exit code, when it exited normally.
  bool Crashed = false; ///< Killed by a signal, or a Windows exception.
  std::string Crash;    ///< "SIGSEGV", "access violation (0xC0000005)", ...
  std::string Output;   ///< Standard output and standard error, merged.
};

/// The name of a POSIX signal, "SIGSEGV", or "signal N".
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

/// A readable name for a Windows exception code.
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

/// An exit code that is really an NTSTATUS error (0xC.......) means the
/// process died of an exception.
inline bool isExceptionCode(std::uint32_t code) {
  return (code & 0xF0000000u) == 0xC0000000u || code == 0x80000003u;
}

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

/// Quote one argument so that the C runtime's argv splitting gives it back
/// unchanged (the inverse of cli::detail::splitCommandLine).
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

/// The path of the running executable, or an empty string.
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
#else
  std::string path(4096, '\0');
  const ssize_t n = ::readlink("/proc/self/exe", path.data(), path.size());
  if (n <= 0)
    return std::string();
  path.resize(static_cast<std::size_t>(n));
  return path;
#endif
}

/// Run `program` with `args` (argv[1...]), wait for it, and return how it
/// ended with its merged output. The child inherits the environment and
/// the working directory.
inline ProcessResult runProcess(const std::string &program,
                                const std::vector<std::string> &args) {
  ProcessResult result;
#if defined(_WIN32)
  SECURITY_ATTRIBUTES security{};
  security.nLength = sizeof(security);
  security.bInheritHandle = TRUE;
  HANDLE readEnd = nullptr;
  HANDLE writeEnd = nullptr;
  if (!::CreatePipe(&readEnd, &writeEnd, &security, 0))
    return result;
  ::SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);

  std::wstring commandLine = quoteArgument(widen(program));
  for (const auto &arg : args)
    commandLine += L" " + quoteArgument(widen(arg));

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);
  startup.hStdOutput = writeEnd;
  startup.hStdError = writeEnd;
  PROCESS_INFORMATION process{};
  const std::wstring application = widen(program);
  const BOOL started =
      ::CreateProcessW(application.c_str(), commandLine.data(), nullptr,
                       nullptr, TRUE, 0, nullptr, nullptr, &startup, &process);
  ::CloseHandle(writeEnd);
  if (!started) {
    ::CloseHandle(readEnd);
    return result;
  }
  result.Started = true;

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
  int pipeEnds[2];
  if (::pipe(pipeEnds) != 0)
    return result;

  std::vector<char *> argv;
  argv.push_back(const_cast<char *>(program.c_str()));
  for (const auto &arg : args)
    argv.push_back(const_cast<char *>(arg.c_str()));
  argv.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipeEnds[0]);
    ::close(pipeEnds[1]);
    return result;
  }
  if (pid == 0) {
    ::dup2(pipeEnds[1], 1);
    ::dup2(pipeEnds[1], 2);
    ::close(pipeEnds[0]);
    ::close(pipeEnds[1]);
    ::execv(program.c_str(), argv.data());
    ::_exit(127);
  }
  ::close(pipeEnds[1]);
  result.Started = true;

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
