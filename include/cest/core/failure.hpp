#ifndef CEST_CORE_FAILURE_HPP
#define CEST_CORE_FAILURE_HPP

/**
 * @file cest/core/failure.hpp
 * @brief cest::AssertionError, and how a failure reaches the running test:
 * thrown, recorded by a soft expectation, or handed over by an asynchronous
 * test's other threads.
 */

#include "cest/utils/source_location.hpp"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace cest {

/**
 * @brief Error that we raise when assertion failed.
 *
 * `what()` is the failure message; where() is the `expect()` call that
 * failed, when known (see detail::hasLocation).
 */
struct AssertionError : std::runtime_error {
  using std::runtime_error::runtime_error;

  /// @brief A failure at a known place.
  /// @param message The failure message.
  /// @param where The `expect()` call that failed.
  AssertionError(const std::string &message,
                 const detail::SourceLocation &where)
      : std::runtime_error(message), Where(where) {}

  /// @brief The `expect()` call that failed.
  /// @return Its location; empty when unknown.
  const detail::SourceLocation &where() const noexcept { return Where; }

private:
  detail::SourceLocation Where{};
};

namespace detail {

/// @brief A failure of a soft expectation, kept until the end of its test.
struct SoftFailure {
  std::string Message;    ///< The failure message.
  SourceLocation Where{}; ///< The `expect()` call that failed.
};

/// @brief The soft failures of the running test, and how many cest::soft
/// blocks are open. Per thread: an expectation on another thread is not
/// seen.
struct SoftState {
  int Depth = 0;                     ///< Open cest::soft blocks.
  std::vector<SoftFailure> Failures; ///< Recorded so far.
};

/// @brief This thread's soft state.
/// @return A reference to it.
inline SoftState &softState() {
  thread_local SoftState state;
  return state;
}

/// @brief The messages of the cest::Info and CEST_CAPTURE scopes open on
/// this thread, outermost first; and those of the scopes an exception left,
/// for a test that ends with an exception rather than an assertion.
struct InfoState {
  std::vector<std::string> Messages; ///< The open scopes'.
  std::vector<std::string> Unwound;  ///< The scopes an exception left.
};

/// @brief This thread's context messages.
/// @return A reference to them.
inline InfoState &infoState() {
  thread_local InfoState state;
  return state;
}

/// @brief The context messages, as lines to append to a failure.
/// @param messages From infoState().
/// @return One "\n  info: ..." line per message.
inline std::string contextLines(const std::vector<std::string> &messages) {
  std::string out;
  for (const auto &message : messages)
    out += "\n  info: " + message;
  return out;
}

/// @brief The state shared by the copies of the cest::Done of a running test.
struct AsyncState {
  std::mutex Mutex;                  ///< Guards the other members.
  std::condition_variable Finished;  ///< Signalled by done() or a failure.
  bool Called = false;               ///< done() was called.
  std::vector<std::string> Failures; ///< From other threads, or done(error).
  std::thread::id TestThread;        ///< The thread running the test.
};

/// @brief The async state of the running test, or null. While it is set, a
/// failure raised on another thread is recorded in it instead of thrown.
/// @return A reference to it; guard it with activeAsyncMutex().
inline std::shared_ptr<AsyncState> &activeAsync() {
  static std::shared_ptr<AsyncState> state;
  return state;
}

/// @brief Guards activeAsync().
/// @return The mutex.
inline std::mutex &activeAsyncMutex() {
  static std::mutex mutex;
  return mutex;
}

/// @brief Records `message` for the running async test, and ends its wait.
/// @param message The failure.
/// @return False when there is no async test, or on its own thread.
inline bool recordAsyncFailure(const std::string &message) {
  std::shared_ptr<AsyncState> state;
  {
    std::lock_guard<std::mutex> lock(activeAsyncMutex());
    state = activeAsync();
  }
  if (!state || std::this_thread::get_id() == state->TestThread)
    return false;
  {
    std::lock_guard<std::mutex> lock(state->Mutex);
    state->Failures.push_back(message);
  }
  state->Finished.notify_all();
  return true;
}

/// Every failing expectation ends here: throw `error`, or, for a soft
/// expectation (softExpect, or inside cest::soft), record it for the end
/// of the test and return. On another thread than a running `cest::Done`
/// test's, it is recorded for that test, and the test ends.
/// @param error The failure.
/// @param soft Whether the expectation was soft.
/// @throws AssertionError `error`, when it is not recorded.
inline void raiseFailure(const AssertionError &error, bool soft) {
  const std::string context = contextLines(infoState().Messages);
  if (recordAsyncFailure(error.what() + context +
                         (hasLocation(error.where())
                              ? std::string("\nat ") +
                                    error.where().file_name() + ":" +
                                    std::to_string(error.where().line())
                              : std::string())))
    return;
  SoftState &state = softState();
  if (soft || state.Depth > 0) {
    state.Failures.push_back({error.what() + context, error.where()});
    return;
  }
  if (context.empty())
    throw error;
  throw AssertionError(error.what() + context, error.where());
}

} // namespace detail

} // namespace cest

#endif // CEST_CORE_FAILURE_HPP
