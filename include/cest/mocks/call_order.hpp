#ifndef CEST_MOCKS_CALL_ORDER_HPP
#define CEST_MOCKS_CALL_ORDER_HPP

#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cest {

/**
 * @brief Records the global order in which mocks were called.
 *
 * Mocks opt in by being constructed with a CallOrder:
 *
 * @code
 * CallOrder order;
 * MockFn<void(std::string)> sendEmail{order};
 * MockFn<void(std::string)> logAudit{order, "logAudit"};
 * // ... code under test ...
 * expect(order).toHaveCalledInOrder(sendEmail, logAudit);
 * @endcode
 *
 * A CallOrder is a cheap handle onto shared state: copies see the same
 * sequence, and mocks keep it alive after the original goes out of scope.
 */
class CallOrder {
public:
  CallOrder() : State(std::make_shared<Shared>()) {}

  /// Calls recorded so far, oldest first, as the identity of each mock.
  std::vector<const void *> sequence() const {
    std::lock_guard<std::mutex> g(State->Mutex);
    return State->Sequence;
  }

  /// Number of calls recorded across every mock using this CallOrder.
  std::size_t size() const {
    std::lock_guard<std::mutex> g(State->Mutex);
    return State->Sequence.size();
  }

  /// Forgets the recorded calls (the registered mocks stay registered).
  void clear() {
    std::lock_guard<std::mutex> g(State->Mutex);
    State->Sequence.clear();
  }

  /// Human readable sequence, e.g. `sendEmail, logAudit, sendEmail`.
  std::string describe() const {
    std::lock_guard<std::mutex> g(State->Mutex);
    if (State->Sequence.empty())
      return "no calls";
    std::string out;
    for (const void *id : State->Sequence) {
      if (!out.empty())
        out += ", ";
      out += labelLocked(id);
    }
    return out;
  }

  /// Label of a registered mock, for failure messages.
  std::string label(const void *id) const {
    std::lock_guard<std::mutex> g(State->Mutex);
    return labelLocked(id);
  }

  // Used by MockFn; not meant to be called directly.

  void registerMock(const void *id, std::string name) {
    std::lock_guard<std::mutex> g(State->Mutex);
    if (name.empty())
      name = "mock#" + std::to_string(State->Names.size() + 1);
    State->Names.emplace_back(id, std::move(name));
  }

  void record(const void *id) {
    std::lock_guard<std::mutex> g(State->Mutex);
    State->Sequence.push_back(id);
  }

private:
  struct Shared {
    std::mutex Mutex;
    std::vector<const void *> Sequence;
    std::vector<std::pair<const void *, std::string>> Names;
  };

  std::string labelLocked(const void *id) const {
    for (const auto &entry : State->Names)
      if (entry.first == id)
        return entry.second;
    return "<unregistered mock>";
  }

  std::shared_ptr<Shared> State;
};

} // namespace cest

#endif // CEST_MOCKS_CALL_ORDER_HPP
