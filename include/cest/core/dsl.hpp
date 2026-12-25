#ifndef CEST_CORE_DSL_HPP
#define CEST_CORE_DSL_HPP

/**
 * @file cest/core/dsl.hpp
 * @brief What a test file is written with: cest::describe, cest::it and their
 * variants, the hooks, setTimeout() and setTags().
 */

#include "cest/core/arguments.hpp"
#include "cest/core/async.hpp"
#include "cest/core/failure.hpp"
#include "cest/core/runner.hpp"
#include "cest/types.hpp"
#include "cest/utils/type_name.hpp"

#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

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

} // namespace cest

#endif // CEST_CORE_DSL_HPP
