#ifndef CEST_MOCKS_MOCK_HPP
#define CEST_MOCKS_MOCK_HPP
// -*-- C++ -*- Header-only

/**
 * @file cest/mocks/mock.hpp
 * @brief MockFn, a recording mock for a function signature, and its
 * expect() matchers.
 *
 * Philosophy :
 *  * No virtual base classes, no interface pollution.
 *  * Parameterize code-under-test by a *dependency type* (template) or by
 *    std::function. In tests, inject a MockFn<R(Args...)>.
 *  * MockFn records every call, supports mockReturnValue / mockImplementation /
 *    mockReturnValueOnce, and exposes Jest-style matchers via expect().
 */
#include "cest/core.hpp"
#include "cest/mocks/arg_matchers.hpp"
#include "cest/mocks/call_order.hpp"

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace cest {

template <typename Signature> class MockFn;

namespace detail {

/// @brief What one call of a mock gave back: a value (`Returned`), or an
/// exception. `Value` holds a copy of the value when it can be copied.
template <typename R> struct MockResult {
  /// @brief The recorded type: the value's, or std::monostate when it
  /// cannot be copied.
  using Stored =
      std::conditional_t<std::is_copy_constructible_v<std::decay_t<R>>,
                         std::decay_t<R>, std::monostate>;
  bool Returned = false;       ///< The call returned; false when it threw.
  bool Pending = true;         ///< The call has not finished yet.
  std::optional<Stored> Value; ///< The returned value, when recorded.
};

/// @brief What one call of a void mock gave back: nothing, or an exception.
template <> struct MockResult<void> {
  bool Returned = false; ///< The call returned; false when it threw.
  bool Pending = true;   ///< The call has not finished yet.
};

/**
 * @brief The failure message of a strict mock called with nothing
 * configured.
 * @param name The mock's name; empty prints "<unnamed>".
 * @param call The arguments of the call.
 * @return E.g. `unexpected call (1, "a") of strict mock fetch: ...`.
 */
template <typename Tuple>
std::string unexpectedCall(const std::string &name, const Tuple &call) {
  return "unexpected call " + printArguments(call) + " of strict mock " +
         (name.empty() ? std::string("<unnamed>") : name) +
         ": it has no implementation, return value or once entry";
}

/**
 * @brief The common part of MockFn<R(Args...)> and MockFn<void(Args...)>.
 *
 * Copies share their state: a copy given to the code under test records
 * into the same calls as the original.
 */
template <typename R, typename... Args> class MockCore {
public:
  /// @brief The recorded arguments of one call, by value.
  using ArgsTuple = std::tuple<std::decay_t<Args>...>;
  /// @brief An implementation of the mock.
  using ImplType = std::function<R(Args...)>;
  /// @brief What one call gave back.
  using Result = MockResult<R>;

  /// @brief Identifies this mock (and every copy of it) in a CallOrder.
  /// @return The address of the shared state.
  const void *identity() const { return Value.get(); }

  /// @brief The arguments of every call so far.
  /// @return One tuple per call, oldest first.
  std::vector<ArgsTuple> calls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls;
  }

  /// @brief What each call gave back, in call order (see MockResult).
  /// @return One result per call.
  std::vector<Result> results() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Results;
  }

  /// @brief The number of calls so far.
  /// @return The count.
  size_t callCount() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls.size();
  }

  /// @brief Whether the mock was called.
  /// @return True after at least one call.
  bool wasCalled() const { return callCount() > 0; }
  /// @brief Whether the mock was called exactly `n` times.
  /// @param n The expected number of calls.
  /// @return True when callCount() is `n`.
  bool wasCalledTimes(size_t n) const { return callCount() == n; }

  /// @brief Whether one call had these arguments, compared with ==.
  /// @param expected One value per argument.
  /// @return True when a call matches.
  bool wasCalledWith(const std::decay_t<Args> &...expected) const {
    auto want = std::make_tuple(expected...);
    std::lock_guard<std::mutex> g(Value->Mutex);
    for (const auto &c : Value->Calls) {
      if (c == want)
        return true;
    }
    return false;
  }

  /// @brief Same, with argument matchers (cest::any, cest::anything,
  /// cest::that) in some positions. The other arguments are compared with ==.
  /// @param expected One value or matcher per argument.
  /// @return True when a call matches.
  template <typename... Expected>
    requires(detail::IsArgMatcher<Expected> || ...)
  bool wasCalledWith(const Expected &...expected) const {
    static_assert(sizeof...(Expected) == sizeof...(Args),
                  "toHaveBeenCalledWith: one expected value per argument");
    const std::tuple<const Expected &...> want(expected...);
    std::lock_guard<std::mutex> g(Value->Mutex);
    for (const auto &c : Value->Calls) {
      if (detail::callMatches(c, want, std::index_sequence_for<Expected...>{}))
        return true;
    }
    return false;
  }

  /// @brief The calls, for failure messages. Arguments are printed like
  /// values (see cest::Printer); the first 10 calls are listed.
  /// @return E.g. `[2 call(s): (1, "a"), (2, "b")]`.
  std::string describeCalls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return detail::describeCallList(Value->Calls);
  }

  /// @brief Whether calls with nothing configured fail the test (see
  /// strict()).
  /// @return True for a strict mock.
  bool isStrict() const { return Value->Strict; }

protected:
  /// @brief What every copy of the mock shares.
  struct State {
    mutable std::mutex Mutex;     ///< Guards the other members.
    std::vector<ArgsTuple> Calls; ///< The arguments of each call.
    std::vector<Result> Results;  ///< What each call gave back.
    std::size_t Cleared = 0;      ///< Calls forgotten by clear() and reset().
    std::deque<ImplType> Once;    ///< ...Once entries, consumed in order.
    /// Shared, not copied per call, so that a mutable lambda keeps its
    /// state.
    std::shared_ptr<ImplType> Impl;
    std::optional<CallOrder> Order; ///< Records the calls, when given.
    bool Strict = false;            ///< See strict().
    std::string Name;               ///< For failure messages.
  };

  /// @brief A mock with nothing configured.
  MockCore() : Value(std::make_shared<State>()) {}

  /// @brief A mock whose calls are also recorded in `order`.
  /// @param order The CallOrder to record into.
  /// @param name The mock's label there.
  MockCore(CallOrder &order, std::string name)
      : Value(std::make_shared<State>()) {
    order.registerMock(identity(), name);
    Value->Order = order;
    Value->Name = std::move(name);
  }

  /// @brief Makes the mock strict.
  /// @param name Its name in failure messages; empty keeps the current one.
  void makeStrict(std::string name) {
    Value->Strict = true;
    if (!name.empty())
      Value->Name = std::move(name);
  }

  /// @brief Sets the implementation.
  /// @param impl Used for every call without a once entry; empty removes it.
  void setImpl(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Impl = impl ? std::make_shared<ImplType>(std::move(impl)) : nullptr;
  }

  /// @brief Queues an implementation for one call.
  /// @param impl Used by the next call without an earlier once entry.
  void addOnce(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Once.push_back(std::move(impl));
  }

  /// @brief Forgets the calls, the results and the configuration.
  void reset() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    forgetCalls();
    Value->Once.clear();
    Value->Impl = nullptr;
  }

  /// @brief Forgets the calls and the results.
  void clear() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    forgetCalls();
  }

  /// @brief Records a call.
  /// @param captured A copy of its arguments.
  /// @return Its number, for resultOf(), and what to run for it (a once entry,
  ///         or the implementation; null when none).
  std::pair<std::size_t, std::shared_ptr<ImplType>> begin(ArgsTuple captured) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.push_back(std::move(captured));
    Value->Results.emplace_back();
    if (Value->Order)
      Value->Order->record(identity());
    std::shared_ptr<ImplType> impl;
    if (!Value->Once.empty()) {
      impl = std::make_shared<ImplType>(std::move(Value->Once.front()));
      Value->Once.pop_front();
    } else {
      impl = Value->Impl;
    }
    return {Value->Cleared + Value->Calls.size() - 1, std::move(impl)};
  }

  /// The result of a call, or null when the mock was cleared since: by its own
  /// implementation, or by another thread. The caller holds the mutex.
  /// @param call The call, from begin().
  /// @return Its result.
  Result *resultOf(std::size_t call) {
    return call < Value->Cleared ? nullptr
                                 : &Value->Results[call - Value->Cleared];
  }

  /// @brief Marks a call as finished by an exception.
  /// @param call The call, from begin().
  void threw(std::size_t call) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    if (Result *result = resultOf(call))
      result->Pending = false;
  }

  /// @brief Fails the test: a call of a strict mock with nothing configured.
  /// @param captured The arguments of the call.
  void unexpected(const ArgsTuple &captured) const {
    detail::raiseFailure(AssertionError(unexpectedCall(Value->Name, captured)),
                         false);
  }

  std::shared_ptr<State> Value; ///< Shared by every copy.

private:
  // The caller holds the mutex.
  void forgetCalls() {
    Value->Cleared += Value->Calls.size();
    Value->Calls.clear();
    Value->Results.clear();
  }
};

} // namespace detail

/**
 * @brief A mock of a function returning `R`: it records every call and
 * returns what it is configured to, like Jest's `jest.fn()`.
 *
 * With nothing configured, a call returns `R{}` (or throws when `R` has no
 * default constructor), unless the mock is strict().
 *
 * @code
 * MockFn<int(int)> square;
 * square.mockImplementation([](int x) { return x * x; });
 * square(3);
 * expect(square).toHaveBeenCalledWith(3);
 * expect(square).toHaveReturnedWith(9);
 * @endcode
 */
template <typename R, typename... Args>
class MockFn<R(Args...)> : public detail::MockCore<R, Args...> {
  using Core = detail::MockCore<R, Args...>;

public:
  using typename Core::ArgsTuple;
  using typename Core::ImplType;

  /// @brief A mock with nothing configured.
  MockFn() = default;

  /// @brief A mock whose calls are also recorded in `order` (see CallOrder).
  /// @param order The CallOrder to record into.
  /// @param name The mock's label in its failure messages.
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Core(order, std::move(name)) {}

  /**
   * @brief A mock that fails the running test when it is called with no
   * implementation, return value or once entry, like gmock's StrictMock.
   * @param name Its name in the failure message.
   * @return The mock.
   */
  static MockFn strict(std::string name = std::string()) {
    MockFn mock;
    mock.makeStrict(std::move(name));
    return mock;
  }

  /// @brief Use `impl` for every call without a once entry.
  /// @param impl Called with the arguments; an empty function removes it.
  /// @return This mock, to chain the configuration.
  MockFn &mockImplementation(ImplType impl) {
    this->setImpl(std::move(impl));
    return *this;
  }

  /// @brief Use `impl` for the next call only; ...Once entries are used in
  /// order, before the implementation or the return value.
  /// @param impl Called with the arguments.
  /// @return This mock, to chain the configuration.
  MockFn &mockImplementationOnce(ImplType impl) {
    this->addOnce(std::move(impl));
    return *this;
  }

  /// @brief Every call without a once entry returns `value`.
  /// @param value The value to return (a copy of it each time).
  /// @return This mock.
  MockFn &mockReturnValue(R value) {
    auto shared = std::make_shared<R>(std::move(value));
    this->setImpl([shared](Args...) -> R { return *shared; });
    return *this;
  }

  /// @brief The next call returns `value`.
  /// @param value The value to return.
  /// @return This mock.
  MockFn &mockReturnValueOnce(R value) {
    auto shared = std::make_shared<std::optional<R>>(std::move(value));
    this->addOnce([shared](Args...) -> R {
      R v = std::move(**shared);
      return v;
    });
    return *this;
  }

  /// @brief Every call throws `error` (a copy of it).
  /// @param error The exception to throw.
  /// @return This mock.
  template <typename E> MockFn &mockThrow(E error) {
    this->setImpl([error](Args...) -> R { throw error; });
    return *this;
  }

  /// @brief The next call throws `error`.
  /// @param error The exception to throw.
  /// @return This mock.
  template <typename E> MockFn &mockThrowOnce(E error) {
    this->addOnce([error](Args...) -> R { throw error; });
    return *this;
  }

  /// @brief Forgets the calls, the results, the once entries and the
  /// implementation.
  /// @return This mock.
  MockFn &mockReset() {
    this->reset();
    return *this;
  }

  /// @brief Forgets the calls and the results; keeps the configuration.
  /// @return This mock.
  MockFn &mockClear() {
    this->clear();
    return *this;
  }

  /**
   * @brief Records the call and runs what is configured for it.
   * @param args The arguments: copied for the record, then forwarded to the
   *        implementation.
   * @return What the once entry or the implementation returned, or `R{}`.
   * @throws std::runtime_error When nothing is configured and `R` has no
   *         default constructor.
   */
  R operator()(Args... args) {
    // The copy is only for the record: the implementation gets `args`.
    auto [call, impl] = this->begin(ArgsTuple(args...));
    if (!impl) {
      if (this->isStrict())
        this->unexpected(ArgsTuple(args...));
      if constexpr (std::is_default_constructible_v<R>) {
        return finish(call, R{});
      } else {
        this->threw(call);
        throw std::runtime_error(
            "MockFn: no return configured for non-default-constructible R");
      }
    }
    try {
      return finish(call, (*impl)(std::forward<Args>(args)...));
    } catch (...) {
      this->threw(call);
      throw;
    }
  }

private:
  R finish(std::size_t call, R value) {
    std::lock_guard<std::mutex> g(this->Value->Mutex);
    if (auto *result = this->resultOf(call)) {
      result->Pending = false;
      result->Returned = true;
      if constexpr (!std::is_same_v<typename Core::Result::Stored,
                                    std::monostate>)
        result->Value = value;
    }
    return value;
  }
};

/**
 * @brief A mock of a function returning nothing: it records every call and
 * runs what it is configured to.
 */
template <typename... Args>
class MockFn<void(Args...)> : public detail::MockCore<void, Args...> {
  using Core = detail::MockCore<void, Args...>;

public:
  using typename Core::ArgsTuple;
  using typename Core::ImplType;

  /// @brief A mock with nothing configured.
  MockFn() = default;

  /// @brief A mock whose calls are also recorded in `order` (see CallOrder).
  /// @param order The CallOrder to record into.
  /// @param name The mock's label in its failure messages.
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Core(order, std::move(name)) {}

  /**
   * @brief A mock that fails the running test when it is called with no
   * implementation or once entry, like gmock's StrictMock.
   * @param name Its name in the failure message.
   * @return The mock.
   */
  static MockFn strict(std::string name = std::string()) {
    MockFn mock;
    mock.makeStrict(std::move(name));
    return mock;
  }

  /// @brief Use `impl` for every call without a once entry.
  /// @param impl Called with the arguments; an empty function removes it.
  /// @return This mock, to chain the configuration.
  MockFn &mockImplementation(ImplType impl) {
    this->setImpl(std::move(impl));
    return *this;
  }

  /// @brief Use `impl` for the next call only; ...Once entries are used in
  /// order, before the implementation.
  /// @param impl Called with the arguments.
  /// @return This mock, to chain the configuration.
  MockFn &mockImplementationOnce(ImplType impl) {
    this->addOnce(std::move(impl));
    return *this;
  }

  /// @brief Every call throws `error`.
  /// @param error The exception to throw.
  /// @return This mock.
  template <typename E> MockFn &mockThrow(E error) {
    this->setImpl([error](Args...) { throw error; });
    return *this;
  }

  /// @brief The next call throws `error`.
  /// @param error The exception to throw.
  /// @return This mock.
  template <typename E> MockFn &mockThrowOnce(E error) {
    this->addOnce([error](Args...) { throw error; });
    return *this;
  }

  /// @brief Forgets the calls, the results, the once entries and the
  /// implementation.
  /// @return This mock.
  MockFn &mockReset() {
    this->reset();
    return *this;
  }

  /// @brief Forgets the calls and the results; keeps the configuration.
  /// @return This mock.
  MockFn &mockClear() {
    this->clear();
    return *this;
  }

  /// @brief Records the call and runs what is configured for it.
  /// @param args The arguments: copied for the record, then forwarded to the
  /// implementation.
  void operator()(Args... args) {
    // The copy is only for the record: the implementation gets `args`.
    auto [call, impl] = this->begin(ArgsTuple(args...));
    if (!impl) {
      if (this->isStrict())
        this->unexpected(ArgsTuple(args...));
    } else {
      try {
        (*impl)(std::forward<Args>(args)...);
      } catch (...) {
        this->threw(call);
        throw;
      }
    }
    std::lock_guard<std::mutex> g(this->Value->Mutex);
    if (auto *result = this->resultOf(call)) {
      result->Pending = false;
      result->Returned = true;
    }
  }
};

/**
 * @brief The matchers of `expect(mock)`: calls, arguments and returned
 * values. Returned by expect(MockFn).
 */
template <typename Sig>
class MockExpectation
    : public AbsExpectation<MockFn<Sig>, MockExpectation<Sig>> {
public:
  /// @brief An expectation on `value`.
  /// @param value The mock (a copy shares its calls).
  /// @param negated True after `.Not()`.
  MockExpectation(MockFn<Sig> value, bool negated = false)
      : AbsExpectation<MockFn<Sig>, MockExpectation<Sig>>(std::move(value),
                                                          negated) {}

  /// @brief Passes when the mock was called at least once.
  void toHaveBeenCalled() const {
    bool r = this->Value.wasCalled();
    if (r == this->Negated)
      fail("toHaveBeenCalled", "");
  }

  /// @brief Passes when the mock was called exactly `n` times.
  /// @param n The expected number of calls.
  void toHaveBeenCalledTimes(size_t n) const {
    bool r = this->Value.wasCalledTimes(n);
    if (r == this->Negated) {
      std::ostringstream os;
      os << n << " (actual: " << this->Value.callCount() << ")";
      fail("toHaveBeenCalledTimes", os.str());
    }
  }

  /// Passes when one recorded call has these arguments. Each expected
  /// argument is a value, compared with ==, or an argument matcher:
  /// cest::any<T>(), cest::anything(), cest::that<T>(predicate).
  /// @param expected One value or matcher per argument of the mock.
  template <typename... Expected>
  void toHaveBeenCalledWith(const Expected &...expected) const {
    bool r = this->Value.wasCalledWith(expected...);
    if (r == this->Negated)
      fail("toHaveBeenCalledWith", describeExpected(expected...),
           this->Value.describeCalls());
  }

  /// Passes when the last recorded call has these arguments (values or
  /// argument matchers, as in toHaveBeenCalledWith). Fails on a mock that
  /// was never called, and passes negated.
  /// @param expected One value or matcher per argument of the mock.
  template <typename... Expected>
  void toHaveBeenLastCalledWith(const Expected &...expected) const {
    const auto calls = this->Value.calls();
    const bool r = !calls.empty() && callMatches(calls.back(), expected...);
    if (r == this->Negated)
      fail("toHaveBeenLastCalledWith", describeExpected(expected...),
           calls.empty() ? std::string("no calls")
                         : "last call " + detail::printArguments(calls.back()) +
                               " of " + std::to_string(calls.size()));
  }

  /// Passes when the `n`th recorded call, counted from 1 like Jest, has
  /// these arguments. Fails when the mock has fewer than `n` calls, and
  /// passes negated.
  /// @param n The call, counted from 1.
  /// @param expected One value or matcher per argument of the mock.
  template <typename... Expected>
  void toHaveBeenNthCalledWith(std::size_t n,
                               const Expected &...expected) const {
    if (n == 0)
      return this->raise(
          AssertionError("expect(mock).toHaveBeenNthCalledWith: n counts "
                         "from 1, got 0",
                         this->Where));
    const auto calls = this->Value.calls();
    const bool r = n <= calls.size() && callMatches(calls[n - 1], expected...);
    if (r == this->Negated) {
      std::string received;
      if (n > calls.size())
        received = "only " + std::to_string(calls.size()) + " call(s)";
      else
        received = "call " + std::to_string(n) + " " +
                   detail::printArguments(calls[n - 1]) + " of " +
                   std::to_string(calls.size());
      fail("toHaveBeenNthCalledWith",
           std::to_string(n) + (sizeof...(Expected) ? ", " : "") +
               describeExpected(expected...),
           received);
    }
  }

  /// Passes when at least one call returned (did not throw).
  void toHaveReturned() const {
    const std::size_t n = returnedCount();
    if ((n > 0) == this->Negated)
      fail("toHaveReturned", "", describeResults());
  }

  /// Passes when exactly `n` calls returned (calls that threw do not
  /// count).
  /// @param n The expected number of calls that returned.
  void toHaveReturnedTimes(std::size_t n) const {
    const std::size_t got = returnedCount();
    if ((got == n) == this->Negated)
      fail("toHaveReturnedTimes", std::to_string(n), describeResults());
  }

  /// Passes when one call returned `expected`: a value, compared with ==,
  /// or an argument matcher (cest::any, cest::that, ...).
  /// @param expected The value or matcher.
  template <typename Expected>
  void toHaveReturnedWith(const Expected &expected) const {
    const auto results = this->Value.results();
    bool r = false;
    for (const auto &result : results)
      r = r || returnedMatches(result, expected);
    if (r == this->Negated)
      fail("toHaveReturnedWith", detail::toStringSafe(expected),
           describeResults());
  }

  /// Passes when the last call returned `expected` (a value or a matcher).
  /// Fails on a mock that was never called, or whose last call threw.
  /// @param expected The value or matcher.
  template <typename Expected>
  void toHaveLastReturnedWith(const Expected &expected) const {
    const auto results = this->Value.results();
    const bool r =
        !results.empty() && returnedMatches(results.back(), expected);
    if (r == this->Negated)
      fail("toHaveLastReturnedWith", detail::toStringSafe(expected),
           describeResults());
  }

private:
  std::size_t returnedCount() const {
    std::size_t n = 0;
    for (const auto &result : this->Value.results())
      n += result.Returned ? 1 : 0;
    return n;
  }

  template <typename Result, typename Expected>
  static bool returnedMatches(const Result &result, const Expected &expected) {
    if constexpr (!requires { result.Value; }) {
      static_assert(sizeof(Expected) == 0,
                    "toHaveReturnedWith: a void mock returns no value");
      return false;
    } else {
      using Stored = typename Result::Stored;
      if constexpr (std::is_same_v<Stored, std::monostate>) {
        static_assert(sizeof(Expected) == 0,
                      "toHaveReturnedWith: the mock's return type cannot be "
                      "copied, so its values are not recorded");
        return false;
      } else {
        return result.Returned && result.Value.has_value() &&
               detail::argumentMatches(*result.Value, expected);
      }
    }
  }

  /// `[2 result(s): 4, threw]`: what each call gave back. The first 10 are
  /// listed.
  std::string describeResults() const {
    const auto results = this->Value.results();
    std::string out = "[" + std::to_string(results.size()) + " result(s)";
    std::size_t shown = 0;
    for (const auto &result : results) {
      if (shown == 10) {
        out += ", ...";
        break;
      }
      out += shown++ == 0 ? ": " : ", ";
      if (result.Pending)
        out += "pending";
      else if (!result.Returned)
        out += "threw";
      else
        out += describeValue(result);
    }
    return out + "]";
  }

  template <typename Result>
  static std::string describeValue(const Result &result) {
    if constexpr (!requires { result.Value; }) {
      return "returned";
    } else if constexpr (std::is_same_v<typename Result::Stored,
                                        std::monostate>) {
      return "returned";
    } else {
      return result.Value ? detail::toStringSafe(*result.Value)
                          : std::string("returned");
    }
  }

  /// Whether one recorded call has the expected arguments.
  template <typename Call, typename... Expected>
  static bool callMatches(const Call &call, const Expected &...expected) {
    static_assert(sizeof...(Expected) == std::tuple_size_v<Call>,
                  "one expected value per argument of the mock");
    const std::tuple<const Expected &...> want(expected...);
    return detail::callMatches(call, want,
                               std::index_sequence_for<Expected...>{});
  }

  /// `received` is printed on the next line, when given.
  void fail(const char *matcher, const std::string &extra,
            const std::string &received = std::string()) const {
    std::ostringstream os;
    os << "expect(mock)" << (this->Negated ? ".not." : ".") << matcher << "("
       << extra << ")";
    if (!received.empty())
      os << "\n  received: " << received;
    this->raise(AssertionError(os.str(), this->Where));
  }

  /// `any<std::string>, 42`: the expected arguments, matchers by their
  /// description.
  template <typename... Expected>
  static std::string describeExpected(const Expected &...expected) {
    std::string out;
    [[maybe_unused]] bool first = true;
    ((out += (first ? "" : ", ") + detail::toStringSafe(expected),
      first = false),
     ...);
    return out;
  }
};

/**
 * @brief Starts an expectation on a mock.
 * @param value The mock.
 * @param where Filled in by the compiler: the line of the expect.
 * @return Its matchers.
 */
template <typename Sig>
MockExpectation<Sig>
expect(MockFn<Sig> value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  MockExpectation<Sig> expectation(std::move(value));
  expectation.setLocation(where);
  return expectation;
}

/// @brief The matchers of `expect(callOrder)`. Returned by expect(CallOrder).
class CallOrderExpectation {
public:
  /// @brief An expectation on `order`.
  /// @param order The recorded sequence (a copy shares it).
  /// @param negated True after `.Not()`.
  explicit CallOrderExpectation(CallOrder order, bool negated = false)
      : Order(std::move(order)), Negated(negated) {}

  /// @brief The negated expectation.
  /// @return A copy whose matchers pass when the order does not hold.
  CallOrderExpectation Not() const {
    CallOrderExpectation negated(Order, !Negated);
    negated.Where = Where;
    negated.Soft = Soft;
    return negated;
  }

  /// @brief See AbsExpectation::setLocation.
  /// @param where The line reported on failure.
  void setLocation(const detail::SourceLocation &where) { Where = where; }

  /// @brief See AbsExpectation::setSoft.
  /// @param soft True for a soft expectation (softExpect).
  void setSoft(bool soft) { Soft = soft; }

  /// Passes when the given mocks were called in this order. Other calls may
  /// happen in between: only the relative order of the listed mocks matters
  /// (a subsequence, not necessarily contiguous). Listing a mock twice
  /// expects two calls of it.
  /// @param mocks The mocks, in the expected order.
  template <typename... Mocks>
  void toHaveCalledInOrder(const Mocks &...mocks) const {
    static_assert(sizeof...(Mocks) >= 1,
                  "toHaveCalledInOrder needs at least one mock");
    const std::vector<const void *> wanted{mocks.identity()...};
    const auto recorded = Order.sequence();

    std::size_t next = 0;
    for (const void *id : recorded) {
      if (next < wanted.size() && id == wanted[next])
        ++next;
    }
    const bool inOrder = next == wanted.size();
    if (inOrder == Negated) {
      std::string expected;
      for (const void *id : wanted) {
        if (!expected.empty())
          expected += ", ";
        expected += Order.label(id);
      }
      std::ostringstream os;
      os << "expect(callOrder)" << (Negated ? ".not." : ".")
         << "toHaveCalledInOrder(" << expected
         << ")\n  recorded calls: " << Order.describe();
      if (!Negated && next < wanted.size())
        os << "\n  stopped matching at: " << Order.label(wanted[next]);
      return detail::raiseFailure(AssertionError(os.str(), Where), Soft);
    }
  }

private:
  CallOrder Order;
  bool Negated;
  bool Soft = false;
  detail::SourceLocation Where{};
};

/**
 * @brief Starts an expectation on the order of mock calls.
 * @param order The CallOrder the mocks record into.
 * @param where Filled in by the compiler: the line of the expect.
 * @return Its matchers.
 */
inline CallOrderExpectation
expect(CallOrder order,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  CallOrderExpectation expectation(std::move(order));
  expectation.setLocation(where);
  return expectation;
}

} // namespace cest

#endif // CEST_MOCKS_MOCK_HPP
