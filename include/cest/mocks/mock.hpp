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
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cest {

template <typename Signature> class MockFn;

template <typename R, typename... Args> class MockFn<R(Args...)> {
public:
  using ArgsTuple = std::tuple<std::decay_t<Args>...>;
  using ImplType = std::function<R(Args...)>;

  MockFn() : Value(std::make_shared<State>()) {}

  /// A mock whose calls are also recorded in `order` (see CallOrder).
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Value(std::make_shared<State>()) {
    order.registerMock(identity(), std::move(name));
    Value->Order = order;
  }

  /// Identifies this mock (and every copy of it) in a CallOrder.
  const void *identity() const { return Value.get(); }

  MockFn &mockImplementation(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Impl = std::move(impl);
    return *this;
  }

  template <typename U = R, std::enable_if_t<!std::is_void_v<U>, int> = 0>
  MockFn &mockReturnValue(U value) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->DefaultReturn = std::move(value);
    return *this;
  }

  template <typename U = R, std::enable_if_t<!std::is_void_v<U>, int> = 0>
  MockFn &mockReturnValueOnce(U value) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->OnceQueue.push_back(std::move(value));
    return *this;
  }

  MockFn &mockReset() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    Value->OnceQueue.clear();
    Value->DefaultReturn.reset();
    Value->Impl = nullptr;
    return *this;
  }

  MockFn &mockClear() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    return *this;
  }

  R operator()(Args... args) {
    ArgsTuple captured(std::forward<Args>(args)...);
    {
      std::lock_guard<std::mutex> g(Value->Mutex);
      Value->Calls.push_back(captured);
      if (Value->Order)
        Value->Order->record(identity());
    }
    if constexpr (std::is_void_v<R>) {
      if (Value->Impl) {
        std::apply(Value->Impl, std::move(captured));
      }
      return;
    } else {
      {
        std::lock_guard<std::mutex> g(Value->Mutex);
        if (!Value->OnceQueue.empty()) {
          R v = std::move(Value->OnceQueue.front());
          Value->OnceQueue.pop_front();
          return v;
        }
      }
      if (Value->Impl) {
        return std::apply(Value->Impl, std::move(captured));
      }
      {
        std::lock_guard<std::mutex> g(Value->Mutex);
        if (Value->DefaultReturn.has_value()) {
          return *Value->DefaultReturn;
        }
      }
      if constexpr (std::is_default_constructible_v<R>) {
        return R{};
      } else {
        throw std::runtime_error(
            "MockFn: no return configured for non-default-constructible R");
      }
    }
  }

  std::vector<ArgsTuple> calls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls;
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

private:
  struct State {
    mutable std::mutex Mutex;
    std::vector<ArgsTuple> Calls;
    std::optional<R> DefaultReturn;
    std::deque<R> OnceQueue;
    ImplType Impl;
    std::optional<CallOrder> Order;
  };

  std::shared_ptr<State> Value;
};

template <typename... Args> class MockFn<void(Args...)> {
public:
  using ArgsTuple = std::tuple<std::decay_t<Args>...>;
  using ImplType = std::function<void(Args...)>;

  MockFn() : Value(std::make_shared<State>()) {}

  /// A mock whose calls are also recorded in `order` (see CallOrder).
  explicit MockFn(CallOrder &order, std::string name = std::string())
      : Value(std::make_shared<State>()) {
    order.registerMock(identity(), std::move(name));
    Value->Order = order;
  }

  /// Identifies this mock (and every copy of it) in a CallOrder.
  const void *identity() const { return Value.get(); }

  MockFn &mockImplementation(ImplType impl) {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Impl = std::move(impl);
    return *this;
  }

  MockFn &mockReset() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    Value->Impl = nullptr;
    return *this;
  }

  MockFn &mockClear() {
    std::lock_guard<std::mutex> g(Value->Mutex);
    Value->Calls.clear();
    return *this;
  }

  void operator()(Args... args) {
    ArgsTuple captured(std::forward<Args>(args)...);
    {
      std::lock_guard<std::mutex> g(Value->Mutex);
      Value->Calls.push_back(captured);
      if (Value->Order)
        Value->Order->record(identity());
    }
    if (Value->Impl) {
      std::apply(Value->Impl, std::move(captured));
    }
  }

  std::vector<ArgsTuple> calls() const {
    std::lock_guard<std::mutex> g(Value->Mutex);
    return Value->Calls;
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

private:
  struct State {
    mutable std::mutex Mutex;
    std::vector<ArgsTuple> Calls;
    ImplType Impl;
    std::optional<CallOrder> Order;
  };

  std::shared_ptr<State> Value;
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

private:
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
