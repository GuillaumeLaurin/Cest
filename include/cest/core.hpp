#ifndef CEST_CORE_HPP
#define CEST_CORE_HPP
// -*- C++ -*- Header-only

/**
 * @file cest/core.hpp
 * @brief The core of Cest: expectations and their matchers, the Runner,
 * describe / it / hooks, and the main entry point.
 */
#include "cest/type_traits.hpp"

#include "cest/types.hpp"

#include "cest/utils/suite.hpp"

#include "cest/utils/test_case.hpp"

#include "cest/utils/colors.hpp"

#include "cest/utils/diff.hpp"

#include "cest/reporters/i_reporter.hpp"

#include "cest/reporters/console_reporter.hpp"

#include "cest/reporters/junit_reporter.hpp"

#include "cest/reporters/summary_reporter.hpp"

#include "cest/reporters/github_reporter.hpp"

#include "cest/reporters/json_reporter.hpp"

#include "cest/reporters/tap_reporter.hpp"

#include "cest/utils/test_path.hpp"

#include "cest/utils/float_compare.hpp"
#include "cest/utils/type_name.hpp"

#include "cest/utils/ordering.hpp"

#include "cest/utils/failure_cache.hpp"

#include "cest/cli.hpp"

#include "cest/core/async.hpp"
#include "cest/core/child_protocol.hpp"
#include "cest/core/expect.hpp"
#include "cest/core/failure.hpp"
#include "cest/core/global_hooks.hpp"
#include "cest/core/info.hpp"
#include "cest/core/leak_window.hpp"
#include "cest/core/printers.hpp"
#include "cest/core/runner.hpp"

#include "cest/utils/crash_handler.hpp"

#include "cest/utils/process.hpp"
#include "cest/utils/snapshot.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "cest/utils/source_location.hpp"
#include "cest/utils/windows.hpp"

namespace cest {

namespace detail {

/// The body of an `it` that takes a cest::Done: run `fn`, then wait for
/// done(). With a timeout, the watchdog ends a test that never calls it;
/// without one, the test fails after DefaultAsyncWait.
/// @param fn The test's body; it takes a cest::Done.
/// @return The body the runner runs.
template <typename Fn> Void asyncTest(Fn fn) {
  return [fn]() {
    auto state = std::make_shared<AsyncState>();
    state->TestThread = std::this_thread::get_id();
    struct Activation {
      explicit Activation(const std::shared_ptr<AsyncState> &s) {
        std::lock_guard<std::mutex> lock(activeAsyncMutex());
        activeAsync() = s;
      }
      ~Activation() {
        std::lock_guard<std::mutex> lock(activeAsyncMutex());
        activeAsync().reset();
      }
    } activation(state);

    fn(Done(state));

    const auto timeout = Runner::instance().currentTimeout();
    std::unique_lock<std::mutex> lock(state->Mutex);
    const auto ended = [&] {
      return state->Called || !state->Failures.empty();
    };
    if (timeout.count() > 0) {
      // The watchdog fires first and reports the timeout.
      state->Finished.wait(lock, ended);
    } else if (!state->Finished.wait_for(lock, DefaultAsyncWait, ended)) {
      throw AssertionError("done() was not called within " +
                           std::to_string(DefaultAsyncWait.count()) +
                           " ms; set a timeout to wait longer");
    }
    if (state->Failures.empty())
      return;
    std::string message = state->Failures.front();
    for (std::size_t i = 1; i < state->Failures.size(); ++i)
      message += "\n" + state->Failures[i];
    throw AssertionError(message);
  };
}

} // namespace detail

namespace methods {

/// @brief What `it` and `describe` have in common: a plain, a skipped and
/// a focused form.
class Block {
public:
  virtual ~Block() = default;

  /// @brief Registers a test or describe block.
  /// @param name Its name.
  /// @param body Its body.
  virtual void operator()(const std::string &name, const Void &body) = 0;

  /// @brief Registers it skipped (`.skip`): it does not run.
  /// @param name Its name.
  /// @param body Its body.
  virtual void skip(const std::string &name, const Void &body) = 0;

  /// @brief Registers it focused (`.only`): only focused tests run.
  /// @param name Its name.
  /// @param body Its body.
  virtual void only(const std::string &name, const Void &body) = 0;
};

} // namespace methods

namespace detail {

/// @brief Whether an it.each row is a tuple or a pair, as `value`.
template <typename T> struct IsTupleRow : std::false_type {};
/// @brief Whether an it.each row is a tuple: it is.
template <typename... Ts>
struct IsTupleRow<std::tuple<Ts...>> : std::true_type {};
/// @brief Whether an it.each row is a pair: it is.
template <typename A, typename B>
struct IsTupleRow<std::pair<A, B>> : std::true_type {};

/// @brief Values printed with toStringSafe, separated by commas.
/// @param arguments The values.
/// @return E.g. `1, "a"`.
template <typename... Ts>
std::string joinArguments(const std::tuple<Ts...> &arguments) {
  std::string out;
  std::apply(
      [&out](const auto &...items) {
        [[maybe_unused]] bool first = true;
        ((out += (first ? "" : ", ") + toStringSafe(items), first = false),
         ...);
      },
      arguments);
  return out;
}

/// @brief The arguments of one call, printed with toStringSafe.
/// @param arguments The values.
/// @return E.g. `(1, "a")`.
template <typename... Ts>
std::string printArguments(const std::tuple<Ts...> &arguments) {
  return "(" + joinArguments(arguments) + ")";
}

/// The parameters of a function type, decayed, as a tuple:
/// `void(int low, int high)` gives `std::tuple<int, int>`. Used by
/// CEST_MATCHER_ARGS to store a matcher's arguments.
template <typename Signature> struct ParameterTuple;
/// @cond CEST_SPECIALIZATIONS
template <typename... Ps> struct ParameterTuple<void(Ps...)> {
  using type = std::tuple<std::decay_t<Ps>...>;
};
/// @endcond

/// @brief The calls a mock recorded, the first 10 of them in full.
/// @param calls The recorded arguments.
/// @return E.g. `[2 call(s): (1, "a"), (2, "b")]`.
template <typename Call>
std::string describeCallList(const std::vector<Call> &calls) {
  constexpr std::size_t Listed = 10;
  std::string out = "[" + std::to_string(calls.size()) + " call(s)";
  for (std::size_t i = 0; i < calls.size() && i < Listed; ++i)
    out += (i == 0 ? ": " : ", ") + printArguments(calls[i]);
  if (calls.size() > Listed)
    out += ", " + std::string(Ellipsis) + " (" +
           std::to_string(calls.size() - Listed) + " more)";
  return out + "]";
}

/// A value as it appears in an `it.each` name: like in failure messages,
/// except that a string or a char is written without quotes ("sqlite
/// backend", not "\"sqlite\" backend").
/// @param value The value.
/// @return Its text.
template <typename T> std::string namedValue(const T &value) {
  if constexpr (!HasCestPrinter<T> && PrintedAsString<T>) {
    return isNullCString(value) ? std::string("nullptr")
                                : std::string(std::string_view(value));
  } else if constexpr (!HasCestPrinter<T> && std::is_same_v<T, char>) {
    return std::string(1, value);
  } else {
    return ::cest::detail::toStringSafe(value);
  }
}

/// The elements of `row` as printed in names: `{0}`, `{1}`, ... A tuple or
/// pair gives one element per member; any other row is element `{0}`.
/// @param row The row.
/// @return Its printed elements.
template <typename Row> std::vector<std::string> printedRow(const Row &row) {
  if constexpr (IsTupleRow<Row>::value) {
    return std::apply(
        [](const auto &...items) {
          return std::vector<std::string>{namedValue(items)...};
        },
        row);
  } else {
    return {namedValue(row)};
  }
}

/// `pattern` with every `{N}` replaced by the Nth printed element of the
/// row. A `{N}` past the last element, or anything else in braces, is kept.
/// @param pattern The name pattern.
/// @param items From printedRow().
/// @return The test's name.
inline std::string formatRowName(const std::string &pattern,
                                 const std::vector<std::string> &items) {
  std::string out;
  std::size_t i = 0;
  while (i < pattern.size()) {
    if (pattern[i] == '{') {
      const std::size_t close = pattern.find('}', i + 1);
      if (close != std::string::npos && close > i + 1 && close - i <= 4) {
        const std::string digits = pattern.substr(i + 1, close - i - 1);
        if (std::all_of(digits.begin(), digits.end(),
                        [](char c) { return c >= '0' && c <= '9'; })) {
          const auto index = static_cast<std::size_t>(std::stoul(digits));
          if (index < items.size()) {
            out += items[index];
            i = close + 1;
            continue;
          }
        }
      }
    }
    out += pattern[i];
    ++i;
  }
  return out;
}

/// Whether `fn` can take the members of a tuple or pair row as parameters.
template <typename Fn, typename Row> struct AppliesTo : std::false_type {};
template <typename Fn, typename... Ts>
struct AppliesTo<Fn, std::tuple<Ts...>>
    : std::is_invocable<const Fn &, const Ts &...> {};
template <typename Fn, typename A, typename B>
struct AppliesTo<Fn, std::pair<A, B>>
    : std::is_invocable<const Fn &, const A &, const B &> {};

/// Call `fn` with the row: a tuple or pair is unpacked into the parameters
/// (std::apply) when `fn` takes them, otherwise the row is passed whole.
/// @param fn The test's body.
/// @param row The row.
template <typename Fn, typename Row>
void invokeRow(const Fn &fn, const Row &row) {
  if constexpr (AppliesTo<Fn, Row>::value) {
    std::apply(fn, row);
  } else {
    static_assert(std::is_invocable_v<const Fn &, const Row &>,
                  "the callable of it.each / describe.each must take the "
                  "row, or the members of a tuple row");
    fn(row);
  }
}

} // namespace detail

namespace detail {

/// @brief A typed test's name.
/// @param name The name given to forTypes.
/// @return E.g. `adds zero <int>`.
template <typename T> std::string typedName(const std::string &name) {
  return name + " <" + ::cest::TypeName<T>::name() + ">";
}

/// Call `visit.template operator()<T>()` for each of Ts, or for each type
/// of a single std::tuple<...>.
template <typename... Ts> struct TypeVisitor {
  /// @brief Visits each type.
  /// @param visit Called as `visit.template operator()<T>()`.
  template <typename Visit> static void run(Visit &visit) {
    (visit.template operator()<Ts>(), ...);
  }
};
/// @cond CEST_SPECIALIZATIONS
template <typename... Ts> struct TypeVisitor<std::tuple<Ts...>> {
  template <typename Visit> static void run(Visit &visit) {
    (visit.template operator()<Ts>(), ...);
  }
};

/// @endcond

/// @brief Calls `visit` for each of Ts (see TypeVisitor).
/// @param visit Called as `visit.template operator()<T>()`.
template <typename... Ts, typename Visit> void forEachType(Visit visit) {
  static_assert(sizeof...(Ts) > 0, "forTypes needs at least one type");
  TypeVisitor<Ts...>::run(visit);
}

} // namespace detail

/// The options of one test: `it(name, fn, {.Timeout = 500ms})`.
struct TestOptions {
  /// Fail the test when it (with its beforeEach / afterEach) runs longer.
  /// 0 = the describe's or the command line's timeout.
  std::chrono::milliseconds Timeout{0};
  /// Run a failing test again up to this many times; it passes if a run
  /// passes, and is reported as flaky. -1 = the command line's (--retries).
  int Retries = -1;
  /// Tags, for --tag / --exclude-tag and CTest labels. Added to those of
  /// the enclosing describes (cest::setTags).
  std::vector<std::string> Tags{};
  /// Check this test for memory leaks (needs CEST_LEAK_DETECTION): true or
  /// false whatever --detect-leaks says; empty = --detect-leaks.
  std::optional<bool> DetectLeaks{};
};

namespace methods {

/**
 * @brief What `it.each(rows)` and `describe.each(rows)` return: call it with
 *        a name pattern and a callable to register one test (or describe
 *        block) per row.
 */
template <typename Row, bool IsDescribe> class Each {
public:
  /// @brief The rows, one test or describe block each.
  /// @param rows The rows.
  explicit Each(std::vector<Row> rows) : Rows(std::move(rows)) {}

  /// @brief Registers one test or describe block per row.
  /// @param pattern The name; `{0}`, `{1}`, ... are the row's elements.
  /// @param fn The body; it takes the row, or the members of a tuple row.
  template <typename Fn>
  void operator()(const std::string &pattern, Fn fn) const {
    for (const Row &row : Rows) {
      const std::string name =
          detail::formatRowName(pattern, detail::printedRow(row));
      if constexpr (IsDescribe) {
        Runner::instance().beginDescribe(name);
        detail::invokeRow(fn, row);
        Runner::instance().endDescribe();
      } else {
        Runner::instance().addTest(name,
                                   [fn, row]() { detail::invokeRow(fn, row); });
      }
    }
  }

private:
  std::vector<Row> Rows;
};

/**
 * @brief `cest::it`: registers tests. `it(name, fn)`, `it.skip`, `it.only`,
 * `it.todo`, `it.failing`, `it.each` and `it.forTypes`.
 */
class It : public cest::methods::Block {
public:
  using cest::methods::Block::operator();
  using cest::methods::Block::only;
  using cest::methods::Block::skip;

  /// @brief A test with options: `it(name, fn, {.Timeout = 500ms})`.
  /// @param name The test's name.
  /// @param body Its body.
  /// @param options Its timeout, retries, tags and leak check.
  void operator()(const std::string &name, const Void &body,
                  const TestOptions &options) {
    (*this)(name, body);
    Runner::instance().setLastTestTimeout(options.Timeout);
    Runner::instance().setLastTestRetries(options.Retries);
    Runner::instance().setLastTestTags(options.Tags);
    Runner::instance().setLastTestLeakCheck(options.DetectLeaks);
  }

  /// @brief A skipped test with options.
  /// @param name The test's name.
  /// @param body Its body.
  /// @param options Its timeout, retries, tags and leak check.
  void skip(const std::string &name, const Void &body,
            const TestOptions &options) {
    skip(name, body);
    Runner::instance().setLastTestTimeout(options.Timeout);
    Runner::instance().setLastTestRetries(options.Retries);
    Runner::instance().setLastTestTags(options.Tags);
    Runner::instance().setLastTestLeakCheck(options.DetectLeaks);
  }

  /// @brief A focused test with options.
  /// @param name The test's name.
  /// @param body Its body.
  /// @param options Its timeout, retries, tags and leak check.
  void only(const std::string &name, const Void &body,
            const TestOptions &options) {
    only(name, body);
    Runner::instance().setLastTestTimeout(options.Timeout);
    Runner::instance().setLastTestRetries(options.Retries);
    Runner::instance().setLastTestTags(options.Tags);
    Runner::instance().setLastTestLeakCheck(options.DetectLeaks);
  }

  /// An asynchronous test: `fn` takes a cest::Done, and the test ends when
  /// done() is called. See README, "Asynchronous tests".
  /// @param name The test's name.
  /// @param fn Its body; it takes a cest::Done.
  /// @param options Its timeout, retries, tags and leak check.
  template <typename Fn>
    requires std::is_invocable_v<const Fn &, Done>
  void operator()(const std::string &name, Fn fn,
                  const TestOptions &options = {}) {
    (*this)(name, detail::asyncTest(std::move(fn)), options);
  }

  /// @brief A planned test, without a body: reported as todo, never run.
  /// @param name The test's name.
  void todo(const std::string &name) { Runner::instance().todoTest(name); }

  /// A test that is expected to fail, e.g. for a known bug: it passes when
  /// `body` fails, and fails when `body` passes.
  /// @param name The test's name.
  /// @param body Its body.
  /// @param options Its timeout, retries, tags and leak check.
  void failing(const std::string &name, const Void &body,
               const TestOptions &options = {}) {
    (*this)(name, body, options);
    Runner::instance().expectLastTestToFail();
  }

  /**
   * @brief One test per type: `it.forTypes<int, double>("adds zero",
   *        []<typename T>() { ... })` registers "adds zero <int>" and
   *        "adds zero <double>". A single `std::tuple<...>` gives its types.
   *        See README, "Typed tests".
   * @param name The name; " <type>" is appended.
   * @param fn A template lambda, called with each type.
   * @param options The tests' timeout, retries, tags and leak check.
   */
  template <typename... Ts, typename Fn>
  void forTypes(const std::string &name, Fn fn,
                const TestOptions &options = {}) {
    detail::forEachType<Ts...>([&]<typename T>() {
      (*this)(
          detail::typedName<T>(name), [fn]() { fn.template operator()<T>(); },
          options);
    });
  }

  /// One test per row: `it.each<Row>({...})("name {0}", fn)`. See README,
  /// "Parameterized tests".
  /// @param rows The rows.
  /// @return Call it with a name pattern and the body.
  template <typename Row> Each<Row, false> each(std::vector<Row> rows) const {
    return Each<Row, false>(std::move(rows));
  }

  virtual ~It() override = default;

  virtual void operator()(const std::string &name, const Void &body) override {
    Runner::instance().addTest(name, body);
  }

  virtual void skip(const std::string &name, const Void &body) override {
    Runner::instance().skipTest(name, body);
  }

  virtual void only(const std::string &name, const Void &body) override {
    Runner::instance().focusTest(name, body);
  }
};

/**
 * @brief `cest::describe`: groups tests. `describe(name, fn)`,
 * `describe.skip`, `describe.only`, `describe.each` and
 * `describe.forTypes`.
 */
class Describe : public cest::methods::Block {
public:
  /// One describe block per type, like It::forTypes: `describe.forTypes<
  /// std::vector<int>, std::deque<int>>("container", []<typename C>() {
  /// ... })`.
  /// @param name The name; " <type>" is appended.
  /// @param fn A template lambda, called with each type.
  template <typename... Ts, typename Fn>
  void forTypes(const std::string &name, Fn fn) {
    detail::forEachType<Ts...>([&]<typename T>() {
      (*this)(detail::typedName<T>(name),
              [fn]() { fn.template operator()<T>(); });
    });
  }

  /// @brief One describe block per row: `describe.each<Row>({...})("{0}",
  /// fn)`.
  /// @param rows The rows.
  /// @return Call it with a name pattern and the body.
  template <typename Row> Each<Row, true> each(std::vector<Row> rows) const {
    return Each<Row, true>(std::move(rows));
  }

  virtual ~Describe() override = default;

  virtual void operator()(const std::string &name, const Void &body) override {
    Runner::instance().beginDescribe(name);
    body();
    Runner::instance().endDescribe();
  }

  virtual void skip(const std::string &name, const Void &body) override {
    Runner::instance().beginDescribe(name);
    Runner::instance().skipSuite();
    body();
    Runner::instance().endDescribe();
  }

  virtual void only(const std::string &name, const Void &body) override {
    Runner::instance().beginDescribe(name);
    Runner::instance().focusSuite();
    body();
    Runner::instance().endDescribe();
  }
};

} // namespace methods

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

/// @brief Groups tests: `describe("name", [] { ... });`. See methods::Describe.
inline cest::methods::Describe describe;
/// @brief Registers a test: `it("does x", [] { ... });`. See methods::It.
inline cest::methods::It it;

/// @brief Registers a hook in the enclosing describe (or TEST_SUITE): run once
/// before its first test.
/// @param function The hook.
inline void beforeAll(Void function) {
  Runner::instance().addBeforeAll(std::move(function));
}

/// @brief Registers a hook in the enclosing describe (or TEST_SUITE): run once
/// after its last test.
/// @param function The hook.
inline void afterAll(Void function) {
  Runner::instance().addAfterAll(std::move(function));
}

/// @brief Registers a hook in the enclosing describe (or TEST_SUITE): run
/// before each of its tests.
/// @param function The hook.
inline void beforeEach(Void function) {
  Runner::instance().addBeforeEach(std::move(function));
}

/// @brief Registers a hook in the enclosing describe (or TEST_SUITE): run after
/// each of its tests.
/// @param function The hook.
inline void afterEach(Void function) {
  Runner::instance().addAfterEach(std::move(function));
}

/// Default timeout of the tests of the describe (or TEST_SUITE) being
/// defined, and of its nested describes. A test's own timeout wins, and
/// this wins over `--timeout`.
/// @param timeout The timeout; 0 = none.
inline void setTimeout(std::chrono::milliseconds timeout) {
  Runner::instance().setSuiteTimeout(timeout);
}

/// Tags of the describe (or TEST_SUITE) being defined: every test in it,
/// nested describes included, has them. See --tag and --exclude-tag.
/// @param tags The tags.
inline void setTags(const std::vector<std::string> &tags) {
  Runner::instance().addSuiteTags(tags);
}

/// @brief Pastes two tokens (after expanding CEST_CAT's arguments).
#define CEST_CAT_(a, b) a##b
/// @brief Pastes two tokens, once they are expanded: `CEST_CAT(x_,
/// __COUNTER__)`.
#define CEST_CAT(a, b) CEST_CAT_(a, b)
/// Internal symbols are numbered with __COUNTER__, which is unique within a
/// translation unit. (__LINE__ was not: two TEST_SUITEs on one line, or
/// generated by one macro, collided.) The name given to TEST_SUITE is kept in
/// the registration object, so `cest_suite_reg_<N>.SuiteName` shows it in a
/// debugger, and a name reused within one file is reported when the run
/// starts.
#define CEST_TEST_SUITE_IMPL(Name, Id)                                         \
  static void CEST_CAT(cest_suite_fn_, Id)();                                  \
  namespace {                                                                  \
  struct CEST_CAT(CestSuiteReg_, Id) {                                         \
    const char *SuiteName = #Name;                                             \
    CEST_CAT(CestSuiteReg_, Id)() {                                            \
      ::cest::Runner::instance().beginTestSuiteFile(__FILE__, SuiteName);      \
      CEST_CAT(cest_suite_fn_, Id)();                                          \
      ::cest::Runner::instance().endTestSuiteFile();                           \
    }                                                                          \
  };                                                                           \
  static CEST_CAT(CestSuiteReg_, Id) CEST_CAT(cest_suite_reg_, Id);            \
  }                                                                            \
  static void CEST_CAT(cest_suite_fn_, Id)()
/// Clang 21+ reports `__COUNTER__` as a C2y extension under -pedantic, which
/// -pedantic-errors turns into an error in the user's test file.
#if defined(__clang__) && defined(__has_warning)
#if __has_warning("-Wc2y-extensions")
#define CEST_COUNTER_PUSH_                                                     \
  _Pragma("clang diagnostic push")                                             \
      _Pragma("clang diagnostic ignored \"-Wc2y-extensions\"")
#define CEST_COUNTER_POP_ _Pragma("clang diagnostic pop")
#endif
#endif
#ifndef CEST_COUNTER_PUSH_
#define CEST_COUNTER_PUSH_
#define CEST_COUNTER_POP_
#endif
/// @def CEST_COUNTER_PUSH_
/// @brief Silences Clang's warning on `__COUNTER__`, until CEST_COUNTER_POP_.
/// @def CEST_COUNTER_POP_
/// @brief Ends CEST_COUNTER_PUSH_.

/**
 * @brief Defines the tests of a file: `TEST_SUITE(Math) { it(...); }`.
 *
 * The body registers describe blocks, tests and hooks when the program
 * starts; main() runs them. Several TEST_SUITEs of one file are merged.
 *
 * @param Name The suite's name: an identifier or a string literal.
 */
#define TEST_SUITE(Name)                                                       \
  CEST_COUNTER_PUSH_ CEST_TEST_SUITE_IMPL(Name, __COUNTER__) CEST_COUNTER_POP_
/// `CEST_CAPTURE(width, height);` shows `width := 3, height := 0` under
/// any failure of the enclosing scope. See cest::Info.
#define CEST_CAPTURE(...)                                                      \
  CEST_COUNTER_PUSH_ const ::cest::detail::Capture CEST_CAT(                   \
      cest_capture_, __COUNTER__)(#__VA_ARGS__, __VA_ARGS__) CEST_COUNTER_POP_
/// `CEST_GLOBAL_SETUP([] { ... });` at namespace scope: run once before the
/// first test of the binary (once per process that runs tests).
#define CEST_GLOBAL_SETUP(...)                                                 \
  CEST_COUNTER_PUSH_ [[maybe_unused]] static const bool CEST_CAT(              \
      cest_global_, __COUNTER__) =                                             \
      ::cest::detail::registerGlobalSetup(__VA_ARGS__, __FILE__, __LINE__)     \
          CEST_COUNTER_POP_
/// `CEST_GLOBAL_TEARDOWN([] { ... });`: run once after the last test.
#define CEST_GLOBAL_TEARDOWN(...)                                              \
  CEST_COUNTER_PUSH_ [[maybe_unused]] static const bool CEST_CAT(              \
      cest_global_, __COUNTER__) =                                             \
      ::cest::detail::registerGlobalTeardown(__VA_ARGS__, __FILE__, __LINE__)  \
          CEST_COUNTER_POP_
/// `CEST_GLOBAL_FIXTURE(Database);`: a cest::GlobalFixture set up before
/// the first test and torn down after the last; cest::globalFixture<T>().
#define CEST_GLOBAL_FIXTURE(Type)                                              \
  CEST_COUNTER_PUSH_ [[maybe_unused]] static const bool CEST_CAT(              \
      cest_global_, __COUNTER__) =                                             \
      ::cest::detail::registerGlobalFixture<Type>(#Type) CEST_COUNTER_POP_
} // namespace cest

/// Each CEST_MATCHER for a type inherits the expectation that expect() returned
/// for that type until now (the built-in one, or the previous CEST_MATCHER),
/// and takes the next detail::Rank. So any number of matchers can be defined
/// for one type, and all of them are available on `expect(value)`. Define
/// them before the first expect() on that type in the translation unit.
#define CEST_MATCHER(Name, Type, Predicate, Description)                       \
  struct CEST_CAT(Tag_, Name) {};                                              \
  namespace cest {                                                             \
  template <>                                                                  \
  struct has_matcher<Type, CEST_CAT(Tag_, Name)> : std::true_type {};          \
  namespace detail {                                                           \
  using CEST_CAT(CestMatcherBase_, Name) =                                     \
      decltype(::cest::detail::expectImpl(                                     \
          std::declval<Type>(),                                                \
          ::cest::detail::Rank<::cest::detail::MaxMatcherRank>{}));            \
  }                                                                            \
  class CEST_CAT(Expectation, Name)                                            \
      : public ::cest::detail::CEST_CAT(CestMatcherBase_, Name) {              \
    using Base = ::cest::detail::CEST_CAT(CestMatcherBase_, Name);             \
                                                                               \
  public:                                                                      \
    using Base::Base;                                                          \
                                                                               \
    static constexpr int CestMatcherLevel = Base::CestMatcherLevel + 1;        \
    static_assert(CestMatcherLevel <= ::cest::detail::MaxMatcherRank,          \
                  "too many CEST_MATCHERs for one type");                      \
                                                                               \
    CEST_CAT(Expectation, Name) Not() const {                                  \
      CEST_CAT(Expectation, Name) negated(*this);                              \
      negated.Negated = !this->Negated;                                        \
      return negated;                                                          \
    }                                                                          \
                                                                               \
    void Name() const {                                                        \
      auto pred = Predicate;                                                   \
      bool r = pred(this->Value);                                              \
      if (r == this->Negated)                                                  \
        this->fail(#Name, Description);                                        \
    }                                                                          \
  };                                                                           \
  namespace detail {                                                           \
  template <typename T>                                                        \
    requires HasMatcher<std::decay_t<T>, CEST_CAT(Tag_, Name)>                 \
  CEST_CAT(Expectation, Name)                                                  \
  expectImpl(T &&value, Rank<CEST_CAT(Expectation, Name)::CestMatcherLevel>) { \
    if constexpr (std::is_lvalue_reference_v<T> &&                             \
                  std::is_same_v<std::remove_cvref_t<T>, Type>) {              \
      return CEST_CAT(Expectation, Name)(static_cast<const Type &>(value));    \
    } else {                                                                   \
      return CEST_CAT(Expectation, Name)(Type(std::forward<T>(value)));        \
    }                                                                          \
  }                                                                            \
  }                                                                            \
  }

/// A CEST_MATCHER that takes arguments:
///
///   CEST_MATCHER_ARGS(toBeWithin, int, (int low, int high),
///                     [](int v, int low, int high) {
///                       return low <= v && v <= high;
///                     },
///                     "value within range");
///   expect(5).toBeWithin(1, 10);
///
/// `Parameters` is the parenthesised parameter list of the matcher. The
/// arguments are converted to those types, stored, and passed to `Predicate`
/// after the value. A failure prints them: `expect(42).toBeWithin(1, 10)`,
/// with `Description` on the next line. Matchers with and without
/// arguments stack on the same type, in any order.
#define CEST_MATCHER_ARGS(Name, Type, Parameters, Predicate, Description)      \
  struct CEST_CAT(Tag_, Name) {};                                              \
  namespace cest {                                                             \
  template <>                                                                  \
  struct has_matcher<Type, CEST_CAT(Tag_, Name)> : std::true_type {};          \
  namespace detail {                                                           \
  using CEST_CAT(CestMatcherBase_, Name) =                                     \
      decltype(::cest::detail::expectImpl(                                     \
          std::declval<Type>(),                                                \
          ::cest::detail::Rank<::cest::detail::MaxMatcherRank>{}));            \
  }                                                                            \
  class CEST_CAT(Expectation, Name)                                            \
      : public ::cest::detail::CEST_CAT(CestMatcherBase_, Name) {              \
    using Base = ::cest::detail::CEST_CAT(CestMatcherBase_, Name);             \
    using CestParameters =                                                     \
        typename ::cest::detail::ParameterTuple<void Parameters>::type;        \
                                                                               \
  public:                                                                      \
    using Base::Base;                                                          \
                                                                               \
    static constexpr int CestMatcherLevel = Base::CestMatcherLevel + 1;        \
    static_assert(CestMatcherLevel <= ::cest::detail::MaxMatcherRank,          \
                  "too many CEST_MATCHERs for one type");                      \
                                                                               \
    CEST_CAT(Expectation, Name) Not() const {                                  \
      CEST_CAT(Expectation, Name) negated(*this);                              \
      negated.Negated = !this->Negated;                                        \
      return negated;                                                          \
    }                                                                          \
                                                                               \
    template <typename... CestArgs>                                            \
      requires std::is_constructible_v<CestParameters, CestArgs &&...>         \
    void Name(CestArgs &&...arguments) const {                                 \
      const CestParameters stored(std::forward<CestArgs>(arguments)...);       \
      auto pred = Predicate;                                                   \
      const bool r = std::apply(                                               \
          [&](const auto &...items) -> bool {                                  \
            return pred(this->Value, items...);                                \
          },                                                                   \
          stored);                                                             \
      if (r == this->Negated)                                                  \
        this->fail(#Name, ::cest::detail::joinArguments(stored), Description); \
    }                                                                          \
  };                                                                           \
  namespace detail {                                                           \
  template <typename T>                                                        \
    requires HasMatcher<std::decay_t<T>, CEST_CAT(Tag_, Name)>                 \
  CEST_CAT(Expectation, Name)                                                  \
  expectImpl(T &&value, Rank<CEST_CAT(Expectation, Name)::CestMatcherLevel>) { \
    if constexpr (std::is_lvalue_reference_v<T> &&                             \
                  std::is_same_v<std::remove_cvref_t<T>, Type>) {              \
      return CEST_CAT(Expectation, Name)(static_cast<const Type &>(value));    \
    } else {                                                                   \
      return CEST_CAT(Expectation, Name)(Type(std::forward<T>(value)));        \
    }                                                                          \
  }                                                                            \
  }                                                                            \
  }

#include "cest/bench.hpp"
#include "cest/property.hpp"

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define CEST_UNDER_ALLOCATOR_SANITIZER_ 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) ||     \
    __has_feature(memory_sanitizer)
#define CEST_UNDER_ALLOCATOR_SANITIZER_ 1
#endif
#endif

#if defined(CEST_LEAK_DETECTION) && !defined(CEST_LEAK_DETECTION_DEFINED_)
#define CEST_LEAK_DETECTION_DEFINED_
#include "cest/utils/leak_detection.hpp"
#endif

#ifdef CEST_MAIN
int main(int argc, char **argv) {
  // UTF-8 arguments on Windows too, so --exact / --filter match non-ASCII
  // test names.
  const auto args = ::cest::cli::utf8Arguments(argc, argv);
  std::vector<const char *> pointers;
  for (const auto &arg : args)
    pointers.push_back(arg.c_str());
  return ::cest::Runner::instance().run(static_cast<int>(pointers.size()),
                                        pointers.data());
}
#endif // CEST_MAIN

#endif // CEST_CORE_HPP