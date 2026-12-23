// Death tests: toAbort, toExit and toExitWithOutput run the callable in a
// child process (fork on POSIX, this binary again on Windows).
#include "cest/core.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

// AddressSanitizer turns a segmentation fault into exit code 1.
#if defined(__SANITIZE_ADDRESS__)
#define CEST_DEATH_TEST_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define CEST_DEATH_TEST_SANITIZED 1
#endif
#endif

namespace {

int GChildSideEffects = 0;

volatile std::uintptr_t GNullAddress = 0;

std::string messageOf(const cest::Void &check) {
  try {
    check();
  } catch (const cest::AssertionError &e) {
    return e.what();
  }
  return "<no failure>";
}

bool has(const std::string &text, const std::string &part) {
  return text.find(part) != std::string::npos;
}

[[noreturn]] void failWithUsage() {
  std::fputs("error: unknown option '--bad'\n", stderr);
  std::exit(2);
}

} // namespace

TEST_SUITE("death tests") {
  cest::describe("toAbort", []() {
    cest::it("passes when the callable aborts", []() {
      cest::expect(cest::Void([] { std::abort(); })).toAbort();
    });

    cest::it("supports Not()", []() {
      cest::expect(cest::Void([] {})).Not().toAbort();
      cest::expect(cest::Void([] { std::exit(1); })).Not().toAbort();
    });

    cest::it("fails when the callable returns", []() {
      const auto msg =
          messageOf([] { cest::expect(cest::Void([] {})).toAbort(); });
      cest::expect(has(msg, "expect(Value).toAbort()\n  the callable "
                            "returned without ending the process"))
          .toBe(true);
    });

    cest::it("names a crash that is not an abort", []() {
      const auto msg = messageOf([] {
        cest::expect(cest::Void([] {
          *reinterpret_cast<volatile int *>(GNullAddress) = 1;
        })).toAbort();
      });
#if defined(CEST_DEATH_TEST_SANITIZED)
      cest::expect(has(msg, "expect(Value).toAbort()")).toBe(true);
#else
      cest::expect(has(msg, "the callable crashed: ")).toBe(true);
#endif
    });
  });

  cest::describe("toExit", []() {
    cest::it("passes with the right exit code", []() {
      cest::expect(cest::Void([] { std::exit(2); })).toExit(2);
      cest::expect(cest::Void([] { std::exit(0); })).toExit(0);
    });

    cest::it("supports Not()", []() {
      cest::expect(cest::Void([] { std::exit(2); })).Not().toExit(3);
      cest::expect(cest::Void([] {})).Not().toExit(0);
    });

    cest::it("reports the exit code it got", []() {
      const auto msg = messageOf(
          [] { cest::expect(cest::Void([] { std::exit(1); })).toExit(2); });
      cest::expect(has(msg, "toExit(2)\n  the callable exited with code 1"))
          .toBe(true);
    });

    cest::it("reports an exception", []() {
      const auto msg = messageOf([] {
        cest::expect(cest::Void([] {
          throw std::runtime_error("boom");
        })).toExit(2);
      });
      cest::expect(has(msg, "the callable threw: boom")).toBe(true);
    });

    cest::it("shows what the child printed", []() {
      const auto msg = messageOf([] {
        cest::expect(cest::Void([] {
          std::fputs("about to exit\n", stderr);
          std::exit(1);
        })).toExit(2);
      });
      cest::expect(has(msg, "output of the isolated process:\n    about to "
                            "exit"))
          .toBe(true);
    });
  });

  cest::describe("toExitWithOutput", []() {
    cest::it("matches the exit code and the output", []() {
      cest::expect(cest::Void([] {
        failWithUsage();
      })).toExitWithOutput(2, "unknown option");
      cest::expect(cest::Void([] { failWithUsage(); }))
          .Not()
          .toExitWithOutput(2, "something else");
      cest::expect(cest::Void([] { failWithUsage(); }))
          .Not()
          .toExitWithOutput(1, "unknown option");
    });

    cest::it("prints the expected text in its message", []() {
      const auto msg = messageOf([] {
        cest::expect(cest::Void([] {
          failWithUsage();
        })).toExitWithOutput(2, "missing");
      });
      cest::expect(has(msg, "toExitWithOutput(2, \"missing\")")).toBe(true);
    });
  });

  cest::describe("the parent process", []() {
    cest::it("is not affected by the child", []() {
      cest::expect(cest::Void([] {
        ++GChildSideEffects;
        std::exit(0);
      })).toExit(0);
      cest::expect(GChildSideEffects).toBe(0);
    });

    cest::it("runs several death expectations in one test", []() {
      cest::expect(cest::Void([] { std::exit(3); })).toExit(3);
      cest::expect(cest::Void([] { std::abort(); })).toAbort();
      cest::expect(cest::Void([] { std::exit(4); })).toExit(4);
    });

    // A timeout starts the watchdog thread; the child's exit() must not
    // destroy it (std::terminate on a joinable std::thread).
    cest::it("exits cleanly while the watchdog runs",
             []() { cest::expect(cest::Void([] { std::exit(5); })).toExit(5); },
             {.Timeout = std::chrono::milliseconds(10000)});
  });
}
