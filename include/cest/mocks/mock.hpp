#ifndef CEST_MOCKS_MOCK_HPP
#define CEST_MOCKS_MOCK_HPP
// -*-- C++ -*- Header-only

/**
 * @file include/cest/mocks/mock.hpp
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

/// What one call of a mock gave back: a value (`Returned`), or an
/// exception. `Value` holds a copy of the value when it can be copied.
template <typename R> struct MockResult {
  using Stored =
      std::conditional_t<std::is_copy_constructible_v<std::decay_t<R>>,
                         std::decay_t<R>, std::monostate>;
  bool Returned = false;
  bool Pending = true; ///< The call has not finished yet.
  std::optional<Stored> Value;
};

template <> struct MockResult<void> {
  bool Returned = false;
  bool Pending = true;
};

/// "unexpected call (1, \"a\") of a strict mock".
template <typename Tuple>
std::string unexpectedCall(const std::string &name, const Tuple &call) {
  return "unexpected call " + printArguments(call) + " of strict mock " +
         (name.empty() ? std::string("<unnamed>") : name) +
         ": it has no implementation, return value or once entry";
}

/// The common part of MockFn<R(Args...)> and MockFn<void(Args...)>.
template <typename R, typename... Args> class MockCore {
public:
  using ArgsTuple = std::tuple<std::decay_t<Args>...>;
  using ImplType = std::function<R(Args...)>;
  using Result = MockResult<R>;

  /// Identifies this mock (and every copy of it) in a CallOrder.
  const void *identity() const { return Value.get(); }

  std::vector<ArgsTuple> calls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls;
  }

  /// What each call gave back, in call order (see MockResult).
  std::vector<Result> results() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Results;
  }

  size_t callCount() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls.size();
  }

  bool wasCalled() const { return callCount() > 0; }
  bool wasCalledTimes(size_t n) const { return callCount() == n; }

  bool wasCalledWith(const std::decay_t<Args> &...expected) const {
    auto want = std::make_tuple(expected...);
    std::lock_guard<std::mutex> g(Value->Mutex);
    for (const auto &c : Value->Calls) {
      if (c == want)
        return true;
    }
    return false;
  }

  /// Same, with argument matchers (cest::any, cest::anything, cest::that)
  /// in some positions. The other arguments are compared with ==.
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

  /// `[2 call(s): (1, "a"), (2, "b")]`, arguments printed like values in
  /// failure messages (see cest::Printer). The first 10 calls are listed.
  std::string describeCalls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return detail::describeCallList(Value->Calls);
  }

  /// Whether calls with nothing configured fail the test (see strict()).
  bool isStrict() const { return Value->Strict; }

protected:
  struct State {
    mutable std::mutex Mutex;
    std::vector<ArgsTuple> Calls;
    std::vector<Result> Results;
    std::deque<ImplType> Once; ///< ...Once entries, consumed in order.
    /// Shared, not copied per call, so that a mutable lambda keeps its
    /// state.
    std::shared_ptr<ImplType> Impl;
    std::optional<CallOrder> Order;
    bool Strict = false;
    std::string Name;
  };

  MockCore() : Value(std::make_shared<State>()) {}

  MockCore(CallOrder &order, std::string name)
      : Value(std::make_shared<State>()) {
    order.registerMock(identity(), name);
    Value->Order = order;
    Value->Name = std::move(name);
  }

  void makeStrict(std::string name) {
    Value->Strict = true;
    if (!name.empty())
      Value->Name = std::move(name);
  }

  void setImpl(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Impl = impl ? std::make_shared<ImplType>(std::move(impl)) : nullptr;
  }

  void addOnce(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Once.push_back(std::move(impl));
  }

  void reset() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    Value->Results.clear();
    Value->Once.clear();
    Value->Impl = nullptr;
  }

  void clear() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    Value->Results.clear();
  }

  /// Record the call; returns its index and what to run for it (a once
  /// entry, or the implementation; null when none).
  std::pair<std::size_t, std::shared_ptr<ImplType>>
  begin(const ArgsTuple &captured) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.push_back(captured);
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
    return {Value->Calls.size() - 1, std::move(impl)};
  }

  void threw(std::size_t index) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    if (index < Value->Results.size())
      Value->Results[index].Pending = false;
  }

  /// A call of a strict mock with nothing configured.
  void unexpected(const ArgsTuple &captured) const {
    detail::raiseFailure(AssertionError(unexpectedCall(Value->Name, captured)),
                         false);
  }

  std::shared_ptr<State> Value;
};

} // namespace detail

template <typename R, typename... Args>
class MockFn<R(Args...)> : public detail::MockCore<R, Args...> {
  using Core = detail::MockCore<R, Args...>;

public:
  using typename Core::ArgsTuple;
  using typename Core::ImplType;

  MockFn() = default;

  /// A mock whose calls are also recorded in `order` (see CallOrder).
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Core(order, std::move(name)) {}

  /// A mock that fails the running test when it is called with no
  /// implementation, return value or once entry, like gmock's StrictMock.
  static MockFn strict(std::string name = std::string()) {
    MockFn mock;
    mock.makeStrict(std::move(name));
    return mock;
  }

  MockFn &mockImplementation(ImplType impl) {
    this->setImpl(std::move(impl));
    return *this;
  }

  /// Used for the next call only; ...Once entries are used in order,
  /// before the implementation or the return value.
  MockFn &mockImplementationOnce(ImplType impl) {
    this->addOnce(std::move(impl));
    return *this;
  }

  MockFn &mockReturnValue(R value) {
    auto shared = std::make_shared<R>(std::move(value));
    this->setImpl([shared](Args...) -> R { return *shared; });
    return *this;
  }

  MockFn &mockReturnValueOnce(R value) {
    auto shared = std::make_shared<std::optional<R>>(std::move(value));
    this->addOnce([shared](Args...) -> R {
      R v = std::move(**shared);
      return v;
    });
    return *this;
  }

  /// Every call throws `error` (a copy of it).
  template <typename E> MockFn &mockThrow(E error) {
    this->setImpl([error](Args...) -> R { throw error; });
    return *this;
  }

  /// The next call throws `error`.
  template <typename E> MockFn &mockThrowOnce(E error) {
    this->addOnce([error](Args...) -> R { throw error; });
    return *this;
  }

  MockFn &mockReset() {
    this->reset();
    return *this;
  }

  MockFn &mockClear() {
    this->clear();
    return *this;
  }

  R operator()(Args... args) {
    ArgsTuple captured(std::forward<Args>(args)...);
    auto [index, impl] = this->begin(captured);
    if (!impl) {
      if (this->isStrict())
        this->unexpected(captured);
      if constexpr (std::is_default_constructible_v<R>) {
        return finish(index, R{});
      } else {
        this->threw(index);
        throw std::runtime_error(
            "MockFn: no return configured for non-default-constructible R");
      }
    }
    try {
      return finish(index, std::apply(*impl, std::move(captured)));
    } catch (...) {
      this->threw(index);
      throw;
    }
  }

private:
  R finish(std::size_t index, R value) {
    std::lock_guard<std::mutex> g(this->Value->Mutex);
    auto &result = this->Value->Results[index];
    result.Pending = false;
    result.Returned = true;
    if constexpr (!std::is_same_v<typename Core::Result::Stored,
                                  std::monostate>)
      result.Value = value;
    return value;
  }
};

template <typename... Args>
class MockFn<void(Args...)> : public detail::MockCore<void, Args...> {
  using Core = detail::MockCore<void, Args...>;

public:
  using typename Core::ArgsTuple;
  using typename Core::ImplType;

  MockFn() = default;

  /// A mock whose calls are also recorded in `order` (see CallOrder).
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Core(order, std::move(name)) {}

  /// A mock that fails the running test when it is called with no
  /// implementation or once entry, like gmock's StrictMock.
  static MockFn strict(std::string name = std::string()) {
    MockFn mock;
    mock.makeStrict(std::move(name));
    return mock;
  }

  MockFn &mockImplementation(ImplType impl) {
    this->setImpl(std::move(impl));
    return *this;
  }

  MockFn &mockImplementationOnce(ImplType impl) {
    this->addOnce(std::move(impl));
    return *this;
  }

  /// Every call throws `error`.
  template <typename E> MockFn &mockThrow(E error) {
    this->setImpl([error](Args...) { throw error; });
    return *this;
  }

  /// The next call throws `error`.
  template <typename E> MockFn &mockThrowOnce(E error) {
    this->addOnce([error](Args...) { throw error; });
    return *this;
  }

  MockFn &mockReset() {
    this->reset();
    return *this;
  }

  MockFn &mockClear() {
    this->clear();
    return *this;
  }

  void operator()(Args... args) {
    ArgsTuple captured(std::forward<Args>(args)...);
    auto [index, impl] = this->begin(captured);
    if (!impl) {
      if (this->isStrict())
        this->unexpected(captured);
    } else {
      try {
        std::apply(*impl, std::move(captured));
      } catch (...) {
        this->threw(index);
        throw;
      }
    }
    std::lock_guard<std::mutex> g(this->Value->Mutex);
    this->Value->Results[index].Pending = false;
    this->Value->Results[index].Returned = true;
  }
};

template <typename Sig>
class MockExpectation
    : public AbsExpectation<MockFn<Sig>, MockExpectation<Sig>> {
public:
  MockExpectation(MockFn<Sig> value, bool negated = false)
      : AbsExpectation<MockFn<Sig>, MockExpectation<Sig>>(std::move(value),
                                                          negated) {}

  void toHaveBeenCalled() const {
    bool r = this->Value.wasCalled();
    if (r == this->Negated)
      fail("toHaveBeenCalled", "");
  }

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
  void toHaveReturnedTimes(std::size_t n) const {
    const std::size_t got = returnedCount();
    if ((got == n) == this->Negated)
      fail("toHaveReturnedTimes", std::to_string(n), describeResults());
  }

  /// Passes when one call returned `expected`: a value, compared with ==,
  /// or an argument matcher (cest::any, cest::that, ...).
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

template <typename Sig>
MockExpectation<Sig>
expect(MockFn<Sig> value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  MockExpectation<Sig> expectation(std::move(value));
  expectation.setLocation(where);
  return expectation;
}

class CallOrderExpectation {
public:
  explicit CallOrderExpectation(CallOrder order, bool negated = false)
      : Order(std::move(order)), Negated(negated) {}

  CallOrderExpectation Not() const {
    CallOrderExpectation negated(Order, !Negated);
    negated.Where = Where;
    negated.Soft = Soft;
    return negated;
  }

  /// See AbsExpectation::setLocation.
  void setLocation(const detail::SourceLocation &where) { Where = where; }

  /// See AbsExpectation::setSoft.
  void setSoft(bool soft) { Soft = soft; }

  /// Passes when the given mocks were called in this order. Other calls may
  /// happen in between: only the relative order of the listed mocks matters
  /// (a subsequence, not necessarily contiguous). Listing a mock twice
  /// expects two calls of it.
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

inline CallOrderExpectation
expect(CallOrder order,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  CallOrderExpectation expectation(std::move(order));
  expectation.setLocation(where);
  return expectation;
}

} // namespace cest

#endif // CEST_MOCKS_MOCK_HPP
