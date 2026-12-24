#ifndef CEST_CORE_ASYNC_HPP
#define CEST_CORE_ASYNC_HPP

/**
 * @file cest/core/async.hpp
 * @brief cest::Done, the parameter of an asynchronous test, and how long done()
 * and the future matchers wait.
 */

#include "cest/core/failure.hpp"

#include <chrono>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace cest {

/**
 * @brief The parameter of an asynchronous test: `it(name, [](cest::Done
 *        done) { ... })`. The test ends when done() is called, from any
 *        thread. Copies share one state, so a copy can be given to a
 *        callback. See README, "Asynchronous tests".
 */
class Done {
public:
  /// @brief A handle onto the test's state. The runner makes it.
  /// @param state Shared by the copies.
  explicit Done(std::shared_ptr<detail::AsyncState> state)
      : State(std::move(state)) {}

  /// The asynchronous work is over: end the test.
  void operator()() const { finish(std::nullopt); }

  /// @brief The asynchronous work failed: end the test, which fails with
  /// `error`.
  /// @param error The failure message.
  void operator()(const std::string &error) const { finish(error); }

  /// @brief Like done(error), with the exception's what().
  /// @param error The exception; null ends the test as done().
  void operator()(const std::exception_ptr &error) const {
    if (!error) {
      finish(std::nullopt);
      return;
    }
    try {
      std::rethrow_exception(error);
    } catch (const std::exception &e) {
      finish(std::string("threw: ") + e.what());
    } catch (...) {
      finish(std::string("unknown throw"));
    }
  }

private:
  void finish(const std::optional<std::string> &error) const {
    {
      std::lock_guard<std::mutex> lock(State->Mutex);
      State->Called = true;
      if (error)
        State->Failures.push_back("done(error): " + *error);
    }
    State->Finished.notify_all();
  }

  std::shared_ptr<detail::AsyncState> State;
};

namespace detail {

/// How long done() and the future matchers wait: the running test's
/// timeout, or DefaultAsyncWait without one. Defined after Runner.
/// @return The time to wait.
inline std::chrono::milliseconds asyncWaitLimit();

/// @brief The wait of a test with no timeout: 5 s.
inline constexpr std::chrono::milliseconds DefaultAsyncWait{5000};

/// @brief Whether T is a std::future or std::shared_future, as `value`.
template <typename T> struct IsFuture : std::false_type {};
/// @brief Whether T is a std::future: it is.
template <typename T> struct IsFuture<std::future<T>> : std::true_type {};
/// @brief Whether T is a std::shared_future: it is.
template <typename T>
struct IsFuture<std::shared_future<T>> : std::true_type {};

} // namespace detail

} // namespace cest

#endif // CEST_CORE_ASYNC_HPP
