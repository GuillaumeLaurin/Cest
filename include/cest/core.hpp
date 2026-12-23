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
#include <version>

#if defined(__cpp_lib_format) && __cpp_lib_format >= 201907L
#include <format>
#define CEST_HAS_STD_FORMAT 1
#else
#define CEST_HAS_STD_FORMAT 0
#endif

/// @def CEST_HAS_STD_FORMAT
/// @brief 1 when `<format>` is available, else 0.

#include "cest/utils/source_location.hpp"
#include "cest/utils/windows.hpp"

namespace cest {

namespace detail {

/// @brief Whether `str` ends with `suffix`.
/// @param str Any text.
/// @param suffix The ending to look for.
/// @return True when it does.
inline bool endsWith(const std::string &str, const std::string &suffix) {
  if (str.length() < suffix.length())
    return false;
  return str.compare(str.length() - suffix.length(), suffix.length(), suffix) ==
         0;
}
} // namespace detail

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

/// @brief Allocation counters of CEST_LEAK_DETECTION. Constant-initialised and
/// trivially destructible, so the replaced operator new can use them at
/// any time, also before main and after exit.
struct LeakCounters {
  std::atomic<bool> Installed{false};      ///< CEST_LEAK_DETECTION is on.
  std::atomic<bool> UnderSanitizer{false}; ///< ... but turned off.
  /// The window that counts, 0 when none; allocations remember theirs.
  std::atomic<std::uint64_t> Window{0};
  std::atomic<std::uint64_t> LastWindow{0}; ///< The last window started.
  std::atomic<long long> Count{0};          ///< Live allocations of the window.
  std::atomic<long long> Bytes{0};          ///< Their size, in bytes.
};

/// @brief The counters of the program.
inline LeakCounters GLeakCounters;

/// @brief What a test left allocated.
struct LeakReport {
  long long Count = 0; ///< Live allocations.
  long long Bytes = 0; ///< Their size, in bytes.
};

/// @brief Count the allocations from now on (see CEST_LEAK_DETECTION).
inline void beginLeakWindow() {
  auto &c = GLeakCounters;
  c.Count.store(0, std::memory_order_relaxed);
  c.Bytes.store(0, std::memory_order_relaxed);
  c.Window.store(c.LastWindow.fetch_add(1) + 1, std::memory_order_release);
}

/// @brief Stops counting.
/// @return The allocations of the window still alive.
inline LeakReport endLeakWindow() {
  auto &c = GLeakCounters;
  LeakReport report{c.Count.load(std::memory_order_acquire),
                    c.Bytes.load(std::memory_order_acquire)};
  c.Window.store(0, std::memory_order_release);
  return report;
}

/// @brief The failure message of a leak.
/// @param leaks What the test left allocated.
/// @return E.g. "leaked 2 allocations, 96 bytes, during the test".
inline std::string describeLeaks(const LeakReport &leaks) {
  return "leaked " + std::to_string(leaks.Count) + " allocation" +
         (leaks.Count == 1 ? "" : "s") + ", " + std::to_string(leaks.Bytes) +
         " byte" + (leaks.Bytes == 1 ? "" : "s") + ", during the test";
}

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

/**
 * @brief Customisation point: how values of type `T` are printed in failure
 *        messages, diffs, mock call lists and `it.each` names.
 *
 * Specialise it, before the first expectation that prints a `T`, with a
 * static `print` that returns a string:
 *
 * @code
 * template <> struct cest::Printer<Order> {
 *   static std::string print(const Order &o) {
 *     return "Order#" + std::to_string(o.Id);
 *   }
 * };
 * @endcode
 *
 * The second parameter allows partial specialisations constrained with
 * std::enable_if_t. A specialisation wins over std::formatter and
 * operator<<.
 */
template <typename T, typename Enable = void> struct Printer {};

namespace detail {
/// @brief Whether T is a std::pair, as `value`.
template <typename T> struct is_pair : std::false_type {};
/// @brief Whether T is a std::pair: it is.
template <typename A, typename B>
struct is_pair<std::pair<A, B>> : std::true_type {};
/// @brief Whether T is a std::pair.
template <typename T> inline constexpr bool is_pair_v = is_pair<T>::value;

/// @brief Converts to std::string_view.
template <typename T>
concept StringLike = std::is_convertible_v<const T &, std::string_view>;

/// Whether `v` is a null `char *` / `const char *`. A char array (a string
/// literal) is never null, and is not compared with nullptr: GCC rejects that
/// comparison (-Wnonnull-compare).
/// @param v Any value.
/// @return True for a null C string.
template <typename T> bool isNullCString(const T &v) {
  if constexpr (std::is_same_v<std::remove_cv_t<T>, const char *> ||
                std::is_same_v<std::remove_cv_t<T>, char *>) {
    return v == nullptr;
  } else {
    return false;
  }
}

/// `cest::Printer<T>` has been specialised with a usable `print`.
template <typename T>
concept HasCestPrinter = requires(const T &v) {
  { ::cest::Printer<T>::print(v) } -> std::convertible_to<std::string>;
};

/// A class or enum that `std::format` can print. Built-in types keep Cest's
/// own formatting, so messages read the same with or without `<format>`.
#if CEST_HAS_STD_FORMAT
template <typename T>
concept HasStdFormatter =
    (std::is_class_v<T> || std::is_enum_v<T>) &&
    std::is_default_constructible_v<std::formatter<T, char>>;
#else
template <typename T>
concept HasStdFormatter = false;
#endif

/// Strings, printed in quotes in messages so that "1" and 1 differ.
template <typename T>
concept PrintedAsString = std::is_same_v<std::decay_t<T>, std::string> ||
                          std::is_same_v<std::decay_t<T>, std::string_view> ||
                          std::is_same_v<std::decay_t<T>, const char *> ||
                          std::is_same_v<std::decay_t<T>, char *>;

/// @brief `text` between double quotes, with `"`, backslash and control
/// characters escaped.
/// @param text Any text.
/// @return It quoted.
inline std::string quotedString(std::string_view text) {
  static const char Hex[] = "0123456789abcdef";
  std::string out = "\"";
  for (const char c : text) {
    switch (c) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\t':
      out += "\\t";
      break;
    case '\r':
      out += "\\r";
      break;
    default:
      if (static_cast<unsigned char>(c) < 0x20) {
        out += "\\x";
        out += Hex[static_cast<unsigned char>(c) >> 4];
        out += Hex[static_cast<unsigned char>(c) & 0xF];
      } else {
        out += c;
      }
    }
  }
  return out + "\"";
}

/// @brief Whether T is a std::optional, as `value`.
template <typename T> struct IsOptional : std::false_type {};
/// @brief Whether T is a std::optional: it is.
template <typename T> struct IsOptional<std::optional<T>> : std::true_type {};
/// @brief Whether T is a std::tuple, as `value`.
template <typename T> struct IsTuple : std::false_type {};
/// @brief Whether T is a std::tuple: it is.
template <typename... T> struct IsTuple<std::tuple<T...>> : std::true_type {};

/**
 * @brief How a value is printed in failure messages, diffs, mock call lists
 *        and `it.each` names.
 *
 * In order: a cest::Printer<T> specialisation; strings, quoted; a `char`,
 * in single quotes; `bool` as true / false; containers and pairs, element by
 * element with this same function; a class or enum with a std::formatter;
 * anything with operator<<; numbers; `<non-printable>` otherwise.
 *
 * @param v The value.
 * @return Its text.
 */
template <typename T> std::string toStringSafe(const T &v) {
  if (isNullCString(v))
    return "nullptr";
  if constexpr (HasCestPrinter<T>) {
    return std::string(::cest::Printer<T>::print(v));
  } else if constexpr (PrintedAsString<T>) {
    return quotedString(std::string_view(v));
  } else if constexpr (std::is_same_v<T, char>) {
    return std::string(1, '\'') + v + "'";
  } else if constexpr (std::is_same_v<T, bool>) {
    return v ? "true" : "false";
  } else if constexpr (is_container_v<T> && !std::is_same_v<T, std::string>) {
    std::string result = "[";
    auto iter = v.begin();
    while (iter != v.end()) {
      if (result.size() > MaxValueLength) {
        // Too long to read: say how many elements were left out.
        result += std::string(Ellipsis) + " (" +
                  std::to_string(std::distance(iter, v.end())) + " more";
        return result + ")]";
      }
      result += toStringSafe(*iter);
      if (++iter != v.end()) {
        result += ", ";
      }
    }
    return result + "]";
  } else if constexpr (is_pair_v<T>) {
    return "{" + toStringSafe(v.first) + ": " + toStringSafe(v.second) + "}";
  } else if constexpr (std::is_same_v<T, std::nullopt_t>) {
    return "nullopt";
  } else if constexpr (IsOptional<T>::value) {
    return v ? toStringSafe(*v) : std::string("nullopt");
  } else if constexpr (IsTuple<T>::value) {
    std::string result = "(";
    std::apply(
        [&result](const auto &...items) {
          [[maybe_unused]] bool first = true;
          ((result += (first ? "" : ", ") + toStringSafe(items), first = false),
           ...);
        },
        v);
    return result + ")";
  } else if constexpr (HasStdFormatter<T>) {
    return std::format("{}", v);
  } else if constexpr (is_streamable<T>::value) {
    std::ostringstream os;
    os << v;
    return os.str();
  } else if constexpr (std::is_arithmetic_v<T>) {
    return std::to_string(v);
  } else if constexpr (std::is_convertible_v<T, std::string>) {
    return quotedString(std::string(v));
  } else {
    return "<non-printable>";
  }
}

} // namespace detail

/**
 * @brief The fields toMatchObject() checks; the others are ignored.
 *
 * @code
 * expect(user).toMatchObject(
 *     cest::PartialType<User>{}.field(&User::age, 30));
 * @endcode
 */
template <typename T> class PartialType {
  struct FieldCheck {
    std::function<bool(const T &)> predicate;
    std::function<std::string(const T &)> describe;
  };

public:
  /// @brief Expects the field `ptr` to equal `value`.
  /// @param ptr The field, as `&T::field`.
  /// @param value Its expected value; it needs operator== and operator<<.
  /// @return This builder, to chain the fields.
  template <typename FieldType>
  PartialType &field(FieldType T::*ptr, FieldType value) {
    Checks.push_back({[ptr, value](const T &obj) { return obj.*ptr == value; },
                      [ptr, value](const T &obj) {
                        std::ostringstream os;
                        os << " expected: " << value << "\n"
                           << " received: " << obj.*ptr;
                        return os.str();
                      }});
    return *this;
  }

  /// @brief Checks the fields in the order they were given.
  /// @param obj The object.
  /// @return The expected and received values of the first field that
  ///         differs, or nothing.
  std::optional<std::string> firstFailure(const T &obj) const {
    for (auto &check : Checks) {
      if (!check.predicate(obj))
        return check.describe(obj);
    }
    return std::nullopt;
  }

private:
  std::vector<FieldCheck> Checks;
};

namespace detail {

/**
 * @brief The value given to expect().
 *
 * An lvalue is not copied: the expectation refers to the caller's object,
 * which outlives the `expect(x).matcher(...)` expression. That is what lets
 * move-only types (`std::unique_ptr`) and large containers be checked without
 * a copy. An rvalue (`expect(f())`) is moved into the expectation: inline
 * when it is small and trivially copyable, on the heap otherwise. Copies of
 * the expectation (`.Not()`) share that storage.
 */
template <typename T> class StoredValue {
  static constexpr bool Small =
      std::is_trivially_copyable_v<T> && sizeof(T) <= 4 * sizeof(void *);
  struct NoLocal {};

public:
  /// @brief Refers to the caller's object.
  /// @param ref It must outlive the expectation.
  explicit StoredValue(const T &ref) : Ptr(&ref) {}

  /// @brief Takes a temporary.
  /// @param value Moved inline or to the heap.
  explicit StoredValue(T &&value) {
    if constexpr (Small) {
      Local.emplace(std::move(value));
      Ptr = &*Local;
    } else {
      Owned = std::make_shared<T>(std::move(value));
      Ptr = Owned.get();
    }
  }

  /// @brief Shares the storage of `other`.
  /// @param other The value of the expectation copied.
  StoredValue(const StoredValue &other)
      : Owned(other.Owned), Local(other.Local), Ptr(other.Ptr) {
    if constexpr (Small) {
      if (Local)
        Ptr = &*Local;
    }
  }

  StoredValue &operator=(const StoredValue &) = delete;

  /// @brief The value.
  /// @return A reference to it.
  const T &get() const { return *Ptr; }

private:
  std::shared_ptr<T> Owned;
  std::conditional_t<Small, std::optional<T>, NoLocal> Local;
  const T *Ptr = nullptr;
};

/// `char *` / `const char *`: compared by content, not by address.
template <typename T>
concept CString = std::is_same_v<std::decay_t<T>, const char *> ||
                  std::is_same_v<std::decay_t<T>, char *>;

/// `a == b`, except for two C strings, which are compared by content (two
/// null pointers are equal, a null pointer equals no string).
/// @param a The received value.
/// @param b The expected value.
/// @return Whether they are equal.
template <typename A, typename B> bool valueEquals(const A &a, const B &b) {
  if constexpr (CString<A> && CString<B>) {
    const bool nullA = isNullCString(a);
    const bool nullB = isNullCString(b);
    if (nullA || nullB)
      return nullA && nullB;
    return std::strcmp(a, b) == 0;
  } else {
    return a == b;
  }
}

} // namespace detail

namespace detail {

/// toMatchSnapshot: compare `value` with the snapshot `name` (or the next
/// number) of the running test, writing or updating it as the options say.
/// The details of a failure, or nothing. Defined after Runner.
/// @param value The printed value (see snapshotText()).
/// @param name The snapshot's name; empty numbers it.
/// @param where The `expect()` call.
/// @return The details of a failure, or nothing.
std::optional<std::string> matchSnapshot(const std::string &value,
                                         const std::string &name,
                                         const SourceLocation &where);

/// What a snapshot stores: the text itself for strings, the printed value
/// (see cest::Printer) for everything else.
/// @param value The value.
/// @return Its text.
template <typename T> std::string snapshotText(const T &value) {
  if constexpr (StringLike<T>) {
    if (isNullCString(value))
      return "nullptr";
    return std::string(std::string_view(value));
  } else {
    return toStringSafe(value);
  }
}

/// @brief Splits the text of CEST_CAPTURE's arguments at its top-level
/// commas.
/// @param text The arguments, as the preprocessor wrote them.
/// @return One trimmed name per argument.
inline std::vector<std::string> splitCaptureNames(std::string_view text) {
  std::vector<std::string> names;
  std::string current;
  int depth = 0;
  char quote = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (quote != 0) {
      current += c;
      if (c == '\\' && i + 1 < text.size())
        current += text[++i];
      else if (c == quote)
        quote = 0;
      continue;
    }
    if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(' || c == '[' || c == '{') {
      ++depth;
    } else if (c == ')' || c == ']' || c == '}') {
      --depth;
    } else if (c == ',' && depth == 0) {
      names.push_back(current);
      current.clear();
      continue;
    }
    current += c;
  }
  names.push_back(current);
  for (auto &name : names) {
    const auto first = name.find_first_not_of(" \t\n");
    const auto last = name.find_last_not_of(" \t\n");
    name = first == std::string::npos ? std::string()
                                      : name.substr(first, last - first + 1);
  }
  return names;
}

} // namespace detail

/**
 * @brief A message shown under any failure of its scope (GoogleTest's
 *        SCOPED_TRACE, Catch2's INFO): `cest::Info context("id = ", id);`.
 *
 * The arguments are joined: strings as they are, other values printed as
 * in failure messages (see cest::Printer). The message is kept from the
 * construction to the end of the scope, on the current thread.
 */
class Info {
public:
  /// @brief Opens the scope's message.
  /// @param args Joined into the message.
  template <typename... Args> explicit Info(const Args &...args) {
    std::string message;
    ((message += detail::snapshotText(args)), ...);
    push(std::move(message));
  }

  Info(const Info &) = delete;
  Info &operator=(const Info &) = delete;

  /// @brief Closes the scope's message.
  ~Info() {
    auto &state = detail::infoState();
    // Leaving because of an exception: keep the message for the report.
    if (std::uncaught_exceptions() > Exceptions)
      state.Unwound.insert(state.Unwound.begin(), state.Messages.back());
    state.Messages.pop_back();
  }

protected:
  /// @brief Selects the CEST_CAPTURE constructor.
  struct Captured {};

  /// @brief CEST_CAPTURE: "name := value" for each argument.
  /// @param names The arguments' text (see splitCaptureNames()).
  /// @param args Their values.
  template <typename... Args>
  Info(Captured, std::string_view names, const Args &...args) {
    const auto split = detail::splitCaptureNames(names);
    std::string message;
    std::size_t i = 0;
    const auto add = [&](const auto &value) {
      if (!message.empty())
        message += ", ";
      message += (i < split.size() ? split[i] : std::string("?")) +
                 " := " + detail::toStringSafe(value);
      ++i;
    };
    (add(args), ...);
    push(std::move(message));
  }

private:
  int Exceptions = std::uncaught_exceptions();

  static void push(std::string message) {
    detail::infoState().Messages.push_back(std::move(message));
  }
};

namespace detail {

/// @brief What CEST_CAPTURE declares.
class Capture : public Info {
public:
  /// @brief Opens the scope's message.
  /// @param names The arguments' text.
  /// @param args Their values.
  template <typename... Args>
  Capture(std::string_view names, const Args &...args)
      : Info(Captured{}, names, args...) {}
};

} // namespace detail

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

/**
 * @brief The base of every expectation: the value, `.Not()`, the location,
 * soft mode, toMatchSnapshot() and the failure message.
 * @tparam Actual The type of the value given to expect().
 * @tparam Derived The expectation class (CRTP), returned by Not().
 */
template <typename Actual, typename Derived> class AbsExpectation {
public:
  /// @brief An expectation on the caller's object (not copied).
  /// @param value It must outlive the expectation.
  /// @param negated True after `.Not()`.
  AbsExpectation(const Actual &value, bool negated = false)
      : Stored(value), Value(Stored.get()), Negated(negated) {}

  /// @brief An expectation on a temporary (moved into it).
  /// @param value The value.
  /// @param negated True after `.Not()`.
  AbsExpectation(Actual &&value, bool negated = false)
      : Stored(std::move(value)), Value(Stored.get()), Negated(negated) {}

  /// @brief A copy that shares the value.
  /// @param other The expectation to copy.
  AbsExpectation(const AbsExpectation &other)
      : Stored(other.Stored), Value(Stored.get()), Negated(other.Negated),
        Where(other.Where), Soft(other.Soft) {}

  AbsExpectation &operator=(const AbsExpectation &) = delete;

  virtual ~AbsExpectation() = default;

  /// @brief The negated expectation: `expect(x).Not().toBe(y)`.
  /// @return A copy whose matchers pass when they would fail.
  Derived Not() const {
    Derived negated(static_cast<const Derived &>(*this));
    static_cast<AbsExpectation &>(negated).Negated = !this->Negated;
    return negated;
  }

  /// Where the `expect()` call is, reported with a failure. expect() sets it;
  /// a helper can pass its own caller's location to expect() instead.
  /// @param where The location.
  void setLocation(const detail::SourceLocation &where) { Where = where; }

  /// @brief Where the `expect()` call is.
  /// @return Its location.
  const detail::SourceLocation &location() const { return Where; }

  /// A soft expectation records its failure and lets the test go on; the
  /// test fails at its end (see cest::softExpect).
  /// @param soft True for a soft expectation.
  void setSoft(bool soft) { Soft = soft; }

  /// Compare the value with the snapshot stored for this test, next to the
  /// test file in `__snapshots__/<file>.snap`; the first run writes it.
  /// Unnamed snapshots are numbered in the order of the calls. See README,
  /// "Snapshot testing".
  /// @param name The snapshot's name; empty numbers it.
  void toMatchSnapshot(const std::string &name = std::string()) const {
    if (this->Negated)
      return this->raise(
          AssertionError("toMatchSnapshot() cannot be negated", this->Where));
    const auto failure = detail::matchSnapshot(
        detail::snapshotText(this->Value), name, this->Where);
    if (failure)
      this->fail("toMatchSnapshot",
                 name.empty() ? std::string() : detail::toStringSafe(name),
                 *failure);
  }

protected:
  detail::StoredValue<Actual> Stored; ///< Holds the value.
  const Actual &Value;                ///< The value given to expect().
  bool Negated;                       ///< After `.Not()`.
  detail::SourceLocation Where{};     ///< The `expect()` call.
  bool Soft = false;                  ///< See setSoft().

  /// @brief Throw `error`, or record it when the expectation is soft.
  /// @param error The failure.
  void raise(const AssertionError &error) const {
    detail::raiseFailure(error, Soft);
  }

  /// `details` is an optional explanation (a diff) printed on the lines after
  /// the `expect(...).matcher(...)` summary.
  /// @param matcher The matcher's name.
  /// @param expected What it was given, printed.
  /// @param details The lines under the summary; may be empty.
  void fail(const char *matcher, const std::string &expected,
            const std::string &details = std::string()) const {
    std::ostringstream os;
    os << "expect(" << detail::truncateValue(detail::toStringSafe(this->Value))
       << ")" << (this->Negated ? ".not." : ".") << matcher << "("
       << detail::truncateValue(expected) << ")";
    if (!details.empty())
      os << "\n  " << details;
    this->raise(AssertionError(os.str(), this->Where));
  }
};

/**
 * @brief The matchers of `expect(value)`: equality, comparisons, floats,
 * strings, containers, objects and futures. Returned by expect().
 * @tparam Actual The type of the value.
 */
template <typename Actual>
class Expectation : public AbsExpectation<Actual, Expectation<Actual>> {
public:
  using AbsExpectation<Actual, Expectation<Actual>>::AbsExpectation;

  /// Number of CEST_MATCHERs layered on top of this class for `Actual`.
  static constexpr int CestMatcherLevel = 0;

  /// A std::future or std::shared_future that becomes ready, within the
  /// test's timeout, with a value equal to `expected`.
  /// @param expected The value it should resolve to.
  template <typename Expected>
    requires detail::IsFuture<Actual>::value
  void resolvesTo(const Expected &expected) const {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &value) {
      outcome = "resolved to " + detail::toStringSafe(value);
      return detail::valueEquals(value, expected);
    });
    if (ok == this->Negated)
      futureFail("resolvesTo", detail::toStringSafe(expected), outcome);
  }

  /// A future that becomes ready with a value (or, for std::future<void>,
  /// without an exception), whatever the value.
  void resolves() const
    requires detail::IsFuture<Actual>::value
  {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &) {
      outcome = "it resolved";
      return true;
    });
    if (ok == this->Negated)
      futureFail("resolves", "", outcome);
  }

  /// @brief A future that becomes ready with a value for which `predicate`
  /// holds.
  /// @param predicate Called with the value.
  template <typename Predicate>
    requires detail::IsFuture<Actual>::value
  void resolvesToSatisfy(Predicate predicate) const {
    std::string outcome;
    const bool ok = settle(outcome, [&](const auto &value) {
      outcome = "resolved to " + detail::toStringSafe(value);
      return static_cast<bool>(predicate(value));
    });
    if (ok == this->Negated)
      futureFail("resolvesToSatisfy", "<predicate>", outcome);
  }

  /// A future that becomes ready with an exception of type `E` (or derived
  /// from it).
  template <typename E>
    requires detail::IsFuture<Actual>::value
  void rejectsWith() const {
    std::string outcome;
    bool ok = false;
    auto &future = const_cast<Actual &>(this->Value);
    if (!future.valid()) {
      outcome = "the future has no shared state";
    } else if (future.wait_for(detail::asyncWaitLimit()) !=
               std::future_status::ready) {
      outcome = "it was not ready after " +
                std::to_string(detail::asyncWaitLimit().count()) + " ms";
    } else {
      std::exception_ptr thrown;
      try {
        future.get();
        outcome = "it resolved";
      } catch (...) {
        thrown = std::current_exception();
      }
      if (thrown) {
        // Two steps, so that E may be std::exception itself.
        try {
          std::rethrow_exception(thrown);
        } catch (const E &) {
          ok = true;
        } catch (...) {
          try {
            std::rethrow_exception(thrown);
          } catch (const std::exception &e) {
            outcome = std::string("it threw another exception: ") + e.what();
          } catch (...) {
            outcome = "it threw another exception";
          }
        }
      }
    }
    if (ok == this->Negated)
      futureFail("rejectsWith", detail::typeName<E>(),
                 ok ? "it threw " + detail::typeName<E>() : outcome);
  }

  /**
   * @brief Passes when the value equals `expected` with ==. Floating-point
   * values are compared bit for bit, so NaN is NaN and 0.0 is not -0.0; C
   * strings by content.
   * @param expected The expected value.
   */
  template <typename Expected> void toBe(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = (std::memcmp(&this->Value, &expected, sizeof(Actual)) == 0);
    } else {
      eq = detail::valueEquals(this->Value, expected);
    }
    if (eq == this->Negated)
      this->fail("toBe", detail::toStringSafe(expected), diffFor(expected));
  }

  /// @brief Same as toBe(): equality with ==, floats bit for bit.
  /// @param expected The expected value.
  template <typename Expected> void toEqual(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = (std::memcmp(&this->Value, &expected, sizeof(Actual)) == 0);
    } else {
      eq = detail::valueEquals(this->Value, expected);
    }
    if (eq == this->Negated)
      this->fail("toEqual", detail::toStringSafe(expected), diffFor(expected));
  }

  /// @brief Passes when the value and `expected` have the same type and are
  /// equal, containers element by element.
  /// @param expected The expected value.
  template <typename Expected>
  void toStrictEqual(const Expected &expected) const {
    using A = std::remove_cv_t<std::remove_reference_t<Actual>>;
    using E = std::remove_cv_t<std::remove_reference_t<Expected>>;

    constexpr bool bothCStrings = detail::CString<A> && detail::CString<E>;
    if constexpr (!std::is_same_v<A, E> && !bothCStrings) {
      if (!this->Negated)
        this->fail("toStrictEqual", detail::toStringSafe(expected));
      return;
    } else {
      bool eq = deepEqual(this->Value, expected);

      if (eq == this->Negated) {
        this->fail("toStrictEqual", detail::toStringSafe(expected),
                   diffFor(expected));
      }
    }
  }

  /// @brief Passes when the value converts to true.
  void toBeTruthy() const {
    bool t = static_cast<bool>(this->Value);
    if (t == this->Negated)
      this->fail("toBeTruthy", "truthy value");
  }

  /// @brief Passes when the value converts to false.
  void toBeFalsy() const {
    bool t = static_cast<bool>(this->Value);
    if ((!t) == this->Negated)
      this->fail("toBeFalsy", "falsy value");
  }

  //
  // Numeric Matchers
  //

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is greater than `expected`.
  /// @param expected The number to compare with.
  void toBeGreaterThan(const Expected &expected) const {
    bool r = (this->Value > expected);
    if (r == this->Negated)
      this->fail("toBeGreaterThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is greater than or equal to `expected`.
  /// @param expected The number to compare with.
  void toBeGreaterThanOrEqual(const Expected &expected) const {
    bool r = (this->Value >= expected);
    if (r == this->Negated)
      this->fail("toBeGreaterThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is less than `expected`.
  /// @param expected The number to compare with.
  void toBeLessThan(const Expected &expected) const {
    bool r = (this->Value < expected);
    if (r == this->Negated)
      this->fail("toBeLessThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  /// @brief Passes when the value is less than or equal to `expected`.
  /// @param expected The number to compare with.
  void toBeLessThanOrEqual(const Expected &expected) const {
    bool r = (this->Value <= expected);
    if (r == this->Negated)
      this->fail("toBeLessThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when |value - expected| < 10^-precision / 2, like Jest.
  /// @param expected The expected value.
  /// @param precision The number of decimal digits to check.
  void toBeCloseTo(const float &expected, const uint8_t &precision = 2) {
    float tolerance = std::pow(10.f, static_cast<float>(-precision)) / 2.0f;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when |value - expected| < 10^-precision / 2, like Jest.
  /// @param expected The expected value.
  /// @param precision The number of decimal digits to check.
  void toBeCloseTo(const double &expected, const uint8_t &precision = 2) {
    double tolerance = std::pow(10.0, -static_cast<int>(precision)) / 2.0;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  /// |value - expected| <= margin. On a container of floating-point
  /// values, element by element against a container of expected values.
  /// @param expected A number, or a container of them.
  /// @param margin The largest difference allowed.
  template <typename Expected, typename Margin>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinAbsolute(const Expected &expected,
                          const Margin &margin) const {
    compareFloats("toBeWithinAbsolute", expected,
                  detail::fullPrecision(static_cast<long double>(margin)),
                  [&margin](auto a, auto b) {
                    using T = decltype(a);
                    return detail::withinAbsolute(a, b, static_cast<T>(margin));
                  });
  }

  /// |value - expected| <= epsilon * max(|value|, |expected|), element by
  /// element on containers.
  /// @param expected A number, or a container of them.
  /// @param epsilon The largest relative difference allowed.
  template <typename Expected, typename Epsilon>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinRelative(const Expected &expected,
                          const Epsilon &epsilon) const {
    compareFloats("toBeWithinRelative", expected,
                  detail::fullPrecision(static_cast<long double>(epsilon)),
                  [&epsilon](auto a, auto b) {
                    using T = decltype(a);
                    return detail::withinRelative(a, b,
                                                  static_cast<T>(epsilon));
                  });
  }

  /// At most `ulps` representable values between value and expected,
  /// element by element on containers. ±0 are 0 ULPs apart.
  /// @param expected A number, or a container of them.
  /// @param ulps The largest distance allowed, in units in the last place.
  template <typename Expected>
    requires detail::FloatOrFloatRange<Actual>
  void toBeWithinUlps(const Expected &expected, std::uint64_t ulps) const {
    compareFloats(
        "toBeWithinUlps", expected, std::to_string(ulps),
        [ulps](auto a, auto b) { return detail::withinUlps(a, b, ulps); });
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is NaN.
  void toBeNaN() {
    bool r = std::isnan(this->Value);
    if (r == this->Negated)
      this->fail("toBeNaN", "NaN");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is neither NaN nor infinite.
  void toBeFinite() {
    bool r = std::isfinite(this->Value);
    if (r == this->Negated)
      this->fail("toBeFinite", "finite");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  /// @brief Passes when the value is +∞ or -∞.
  void toBeInfinite() {
    bool r = std::isinf(this->Value);
    if (r == this->Negated)
      this->fail("toBeInfinite", "infinite");
  }

  //
  // String Matchers
  //

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string contains `sub`.
  /// @param sub The text to find.
  void toMatch(const std::string &sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + sub + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string contains `sub`.
  /// @param sub The text to find.
  void toMatch(const char *sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + std::string(sub) + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when `regex` matches part of the string.
  /// @param regex The pattern, as cest::Regex("...").
  void toMatch(const Regex &regex) {
    bool found = false;
    std::smatch matches;
    if (std::regex_search(this->Value, matches, regex.Reg)) {
      if (matches.size()) {
        found = true;
      }
    }
    if (found == this->Negated)
      this->fail("toMatch", "/" + regex.Pattern + "/");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string starts with `prefix`.
  /// @param prefix The expected beginning.
  void toStartWith(const std::string &prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string starts with `prefix`.
  /// @param prefix The expected beginning.
  void toStartWith(const char *prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string ends with `suffix`.
  /// @param suffix The expected end.
  void toEndWith(const std::string &suffix) {
    bool r = detail::endsWith(std::string(this->Value), suffix);
    if (r == this->Negated)
      this->fail("toEndWith", detail::toStringSafe(suffix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  /// @brief Passes when the string ends with `suffix`.
  /// @param suffix The expected end.
  void toEndWith(const char *suffix) {
    bool r = detail::endsWith(std::string(this->Value), suffix);
    if (r == this->Negated)
      this->fail("toEndWith", detail::toStringSafe(suffix));
  }

  //
  // Container Matchers
  //

  template <typename Needle, typename A = Actual,
            std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when an element of the container equals `needle`.
  /// @param needle The element to find, compared with ==.
  void toContain(const Needle &needle) const {
    bool found = false;
    for (const auto &actual : this->Value) {
      if (detail::valueEquals(actual, needle)) {
        found = true;
        break;
      }
    }
    if (found == this->Negated)
      this->fail("toContain", detail::toStringSafe(needle));
  }

  template <typename A = Actual, std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when the container has `length` elements.
  /// @param length The expected size().
  void toHaveLength(const std::size_t &length) {
    bool r = this->Value.size() == length;
    if (r == this->Negated)
      this->fail("toHaveLength", detail::toStringSafe(length));
  }

  template <
      typename Expected, typename A = Actual,
      std::enable_if_t<is_container_v<A>, int> = 0,
      std::enable_if_t<std::is_convertible_v<Expected, typename A::value_type>,
                       int> = 0>
  /// @brief Passes when an element of the container equals `expected`,
  /// nested containers element by element.
  /// @param expected The element to find.
  void toContainEqual(const Expected &expected) {
    bool found = false;
    for (const auto &elem : this->Value) {
      if (deepEqual(elem, expected)) {
        found = true;
        break;
      }
    }
    if (found == this->Negated)
      this->fail("toContainEqual", detail::toStringSafe(expected));
  }

  template <typename A = Actual, std::enable_if_t<is_container_v<A>, int> = 0>
  /// @brief Passes when the container is empty.
  void toBeEmpty() {
    bool r = this->Value.empty();

    if (r == this->Negated)
      this->fail("toBeEmpty",
                 "size=" + detail::toStringSafe(this->Value.size()));
  }

  //
  // Partial Object Matchers
  //

  /// @brief Passes when every field given to `partial` has its value.
  /// @param partial The fields to check (see PartialType).
  void toMatchObject(const PartialType<Actual> &partial) const {
    auto failure = partial.firstFailure(this->Value);
    bool res = !failure.has_value();
    if (res == this->Negated)
      this->fail("toMatchObject", failure.value_or(""));
  }

private:
  /// Compare a value, or two containers element by element, with
  /// `compare(actual, expected)` (a detail::FloatComparison).
  template <typename Expected, typename Compare>
  void compareFloats(const char *matcher, const Expected &expected,
                     const std::string &tolerance,
                     const Compare &compare) const {
    if constexpr (std::is_floating_point_v<Actual>) {
      static_assert(std::is_arithmetic_v<Expected>,
                    "compare a floating-point value with a number");
      const auto expectedValue = static_cast<Actual>(expected);
      const detail::FloatComparison c = compare(this->Value, expectedValue);
      if (c.Matches == this->Negated)
        this->fail(matcher,
                   detail::fullPrecision(expectedValue) + ", " + tolerance,
                   "actual:   " + detail::fullPrecision(this->Value) +
                       "\n  expected: " + detail::fullPrecision(expectedValue) +
                       "\n  distance: " + c.Distance);
    } else {
      using T = std::remove_cvref_t<decltype(*std::begin(this->Value))>;
      std::string mismatch;
      std::size_t actualSize = 0, expectedSize = 0;
      auto e = std::begin(expected);
      const auto eEnd = std::end(expected);
      for (const auto &a : this->Value) {
        ++actualSize;
        if (e == eEnd)
          continue;
        ++expectedSize;
        const T b = static_cast<T>(*e++);
        if (!mismatch.empty())
          continue;
        const detail::FloatComparison c = compare(a, b);
        if (!c.Matches)
          mismatch = "element [" + std::to_string(actualSize - 1) +
                     "]: " + detail::fullPrecision(a) + " vs " +
                     detail::fullPrecision(b) + ", distance " + c.Distance;
      }
      for (; e != eEnd; ++e)
        ++expectedSize;
      if (actualSize != expectedSize)
        mismatch = "sizes differ: " + std::to_string(actualSize) + " vs " +
                   std::to_string(expectedSize) + " expected";
      if (mismatch.empty() == this->Negated)
        this->fail(matcher, detail::toStringSafe(expected) + ", " + tolerance,
                   mismatch.empty() ? std::string("every element is within")
                                    : mismatch);
    }
  }

  /// Wait for the future (at most the test's timeout) and pass its value
  /// to `check`. False, with `outcome` set, when it is not ready, has no
  /// state, or holds an exception.
  template <typename Check>
  bool settle(std::string &outcome, const Check &check) const {
    auto &future = const_cast<Actual &>(this->Value);
    if (!future.valid()) {
      outcome = "the future has no shared state";
      return false;
    }
    if (future.wait_for(detail::asyncWaitLimit()) !=
        std::future_status::ready) {
      outcome = "it was not ready after " +
                std::to_string(detail::asyncWaitLimit().count()) + " ms";
      return false;
    }
    try {
      if constexpr (std::is_void_v<decltype(future.get())>) {
        future.get();
        outcome = "resolved";
        return check(Unit{});
      } else {
        return check(future.get());
      }
    } catch (const std::exception &e) {
      outcome = std::string("it threw: ") + e.what();
    } catch (...) {
      outcome = "it threw an unknown exception";
    }
    return false;
  }

  /// The value of a std::future<void>.
  struct Unit {
    bool operator==(const Unit &) const = default;
  };

  /// A future cannot be printed: name the matcher and the outcome.
  void futureFail(const char *matcher, const std::string &expected,
                  const std::string &outcome) const {
    this->raise(AssertionError(
        std::string("expect(future)") + (this->Negated ? ".not." : ".") +
            matcher + "(" + detail::truncateValue(expected) + ")\n  " + outcome,
        this->Where));
  }

  template <typename T, typename U>
  inline bool deepEqual(const T &a, const U &b) const {
    if constexpr (is_container_v<T> && is_container_v<U>) {
      if (a.size() != b.size())
        return false;
      auto itA = a.begin();
      auto itB = b.begin();
      for (; itA != a.end(); ++itA, ++itB)
        if (!deepEqual(*itA, *itB))
          return false;
      return true;
    } else {
      return detail::valueEquals(a, b);
    }
  }

  /// Explains how `expected` differs from the value, when that is more than
  /// the two printed values already show: where two long strings diverge, or
  /// the first mismatching element of two containers. Empty otherwise.
  template <typename Expected>
  std::string diffFor(const Expected &expected) const {
    using A = std::remove_cv_t<std::remove_reference_t<Actual>>;
    using E = std::remove_cv_t<std::remove_reference_t<Expected>>;
    if constexpr (detail::StringLike<A> && detail::StringLike<E>) {
      if constexpr (detail::CString<A> || detail::CString<E>) {
        if (detail::isNullCString(this->Value) ||
            detail::isNullCString(expected))
          return std::string();
      }
      return detail::stringDiff(std::string(std::string_view(this->Value)),
                                std::string(std::string_view(expected)));
    } else if constexpr (is_container_v<A> && is_container_v<E>) {
      return containerDiff(expected);
    } else {
      return std::string();
    }
  }

  template <typename Expected>
  std::string containerDiff(const Expected &expected) const {
    constexpr bool keyed = requires { typename Actual::mapped_type; };

    auto itA = this->Value.begin();
    auto itE = expected.begin();
    std::size_t i = 0;

    for (; itA != this->Value.end() && itE != expected.end();
         ++itA, ++itE, ++i) {
      if (!(*itA == *itE)) {
        std::string where = "index " + std::to_string(i);
        if constexpr (keyed) {
          if (itA->first == itE->first)
            where += ", key " + detail::toStringSafe(itA->first);
        }
        return "first mismatch at " + where + ": got " +
               detail::truncateValue(detail::toStringSafe(*itA), 200) +
               ", expected " +
               detail::truncateValue(detail::toStringSafe(*itE), 200);
      }
    }

    if (this->Value.size() != expected.size()) {
      return "size mismatch: got " + std::to_string(this->Value.size()) +
             ", expected " + std::to_string(expected.size());
    }

    return std::string();
  }
};

namespace detail {

/// How the callable of a death expectation (toAbort, toExit, ...) ended in
/// its child process.
struct DeathResult {
  bool Skipped = false;  ///< Windows child: another expectation's turn.
  bool Returned = false; ///< It returned without exiting.
  bool Threw = false;    ///< It threw (the message is in Detail).
  bool Aborted = false;  ///< abort(): SIGABRT, or the Windows CRT's abort.
  bool Crashed = false;  ///< Another signal, or a Windows exception.
  bool Exited = false;   ///< exit(ExitCode) or equivalent.
  int ExitCode = 0;      ///< When Exited.
  std::string Detail;    ///< The exception, the crash, or why it did not run.
  std::string Output;    ///< What the child printed, stdout and stderr.
};

/// Run `callable` in a child process (fork on POSIX; on Windows, the test
/// binary again, running only this expectation). Defined after Runner.
/// @param callable The code expected to end the process.
/// @return How it ended.
DeathResult runDeathTest(const Void &callable);

/// @brief How a death expectation's child ended, for failure messages.
/// @param result From runDeathTest().
/// @return "aborted", "exited with code 2", ..., and the child's output.
std::string describeDeath(const DeathResult &result);

} // namespace detail

/**
 * @brief The matchers of `expect([&] { ... })`: exceptions, and death tests
 * (abort, exit). Returned by expect(Void).
 */
class ThrowingExpectation : public AbsExpectation<Void, ThrowingExpectation> {
public:
  /// Passes when the callable aborts (`std::abort`, a failed `assert`,
  /// `std::terminate`). It runs in a child process; see README, "Death
  /// tests".
  void toAbort() const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Aborted, "toAbort()", result);
  }

  /// Passes when the callable ends the process with exit code `code`
  /// (`std::exit`, `std::quick_exit`, `_exit`). It runs in a child process.
  /// @param code The expected exit code.
  void toExit(int code) const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Exited && result.ExitCode == code,
                 "toExit(" + std::to_string(code) + ")", result);
  }

  /// toExit(code), and the child's output (stderr and stdout) contains
  /// `text`.
  /// @param code The expected exit code.
  /// @param text Text the output should contain.
  void toExitWithOutput(int code, const std::string &text) const {
    const auto result = detail::runDeathTest(this->Value);
    if (!result.Skipped)
      checkDeath(result.Exited && result.ExitCode == code &&
                     result.Output.find(text) != std::string::npos,
                 "toExitWithOutput(" + std::to_string(code) + ", " +
                     detail::toStringSafe(text) + ")",
                 result);
  }

  /// @brief An expectation on a callable.
  /// @param value The code to run.
  /// @param negated True after `.Not()`.
  ThrowingExpectation(Void value, bool negated = false)
      : AbsExpectation<Void, ThrowingExpectation>(std::move(value), negated) {}

  /// @brief Passes when the callable throws anything.
  void toThrow() const {
    bool threw = false;
    try {
      this->Value();
    } catch (...) {
      threw = true;
    }
    if (threw == this->Negated) {
      std::ostringstream os;
      os << "expect(Value)" << (this->Negated ? ".not." : ".") << "toThrow()";
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

  /// @brief Passes when the callable throws an `E`, or a type derived from
  /// it.
  /// @tparam E The expected exception type.
  template <typename E> void toThrowType() const {
    bool ok = false;
    try {
      this->Value();
    } catch (const E &) {
      ok = true;
    } catch (...) {
    }
    if (ok == this->Negated) {
      std::ostringstream os;
      os << "expect(Value)" << (this->Negated ? ".not." : ".")
         << "toThrowType<E>()";
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

  /// @brief Passes when the callable throws a std::exception whose what()
  /// is `expected`.
  /// @param expected The whole message.
  void toThrowMessage(const std::string &expected) const {
    bool ok = false;
    std::string message = "";
    try {
      this->Value();
    } catch (const std::exception &e) {
      message = e.what();
      if (e.what() == expected)
        ok = true;
    }
    if (ok == this->Negated) {
      std::ostringstream os;
      os << "expect to " << (this->Negated ? "not " : "") << "throw "
         << expected << " but received " << message;
      return this->raise(AssertionError(os.str(), this->Where));
    }
  }

private:
  void checkDeath(bool ok, const std::string &matcher,
                  const detail::DeathResult &result) const {
    if (ok == this->Negated)
      this->raise(AssertionError(
          "expect(Value)" + std::string(this->Negated ? ".not." : ".") +
              matcher + "\n  " + detail::describeDeath(result),
          this->Where));
  }
};

namespace detail {

/// Priority tag: `Rank<N>` converts to every `Rank<M>` with M < N, and the
/// closest one is the better conversion. Each CEST_MATCHER registered for a
/// type takes the next rank, so the matcher defined last for a type (which
/// inherits the ones before it) is always the one expect() returns.
template <int N>
struct Rank
#ifndef DOXYGEN_RUNNING // Doxygen takes the base for a recursion.
    : Rank<N - 1>
#endif
{
};
/// @brief The lowest rank: the generic expectation.
template <> struct Rank<0> {};

/// How many CEST_MATCHERs can be stacked on one type.
inline constexpr int MaxMatcherRank = 64;

/// Generic expectation, for any type. An lvalue of the expected type is
/// referred to; anything else (an rvalue, a string literal decaying to
/// `const char *`) is stored. See StoredValue.
/// @param value The value given to expect().
/// @return Its expectation.
template <typename T>
Expectation<std::decay_t<T>> expectImpl(T &&value, Rank<0>) {
  using A = std::decay_t<T>;
  if constexpr (std::is_lvalue_reference_v<T> &&
                std::is_same_v<std::remove_cvref_t<T>, A>) {
    return Expectation<A>(static_cast<const A &>(value));
  } else {
    return Expectation<A>(A(std::forward<T>(value)));
  }
}

} // namespace detail

/// @brief Starts an expectation: `expect(value).toBe(42);`.
///
/// The value is taken by reference, never copied when it is an lvalue: see
/// detail::StoredValue. The expectation must not outlive the expression it is
/// used in (`expect(x).toBe(y);`).
///
/// `where` is reported with a failure (`at <file>:<line>`). Leave it out: it
/// defaults to the line of the `expect()` call. A helper that checks values
/// for its caller can take a `std::source_location` parameter defaulted the
/// same way and pass it on, so failures point at the caller.
///
/// @param value The value to check.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its matchers: an Expectation, or the CEST_MATCHER class
///         registered for its type.
template <typename T>
decltype(auto)
expect(T &&value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  auto expectation = expectImpl(std::forward<T>(value),
                                detail::Rank<detail::MaxMatcherRank>{});
  expectation.setLocation(where);
  return expectation;
}

/// @brief Starts an expectation on code: `expect([&] { f(); }).toThrow();`.
/// @param value The code to run.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its matchers.
inline ThrowingExpectation
expect(Void value,
       detail::SourceLocation where = detail::SourceLocation::current()) {
  ThrowingExpectation expectation(std::move(value));
  expectation.setLocation(where);
  return expectation;
}

/// Like expect(), but a failure does not stop the test: it is recorded,
/// the test goes on, and fails at its end with every recorded failure.
/// See README, "Soft assertions".
/// @param value The value to check.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its soft matchers.
template <typename T>
decltype(auto)
softExpect(T &&value,
           detail::SourceLocation where = detail::SourceLocation::current()) {
  auto expectation = expect(std::forward<T>(value), where);
  expectation.setSoft(true);
  return expectation;
}

/// @brief Like expect(Void), soft (see softExpect()).
/// @param value The code to run.
/// @param where Filled in by the compiler: the line of the expect.
/// @return Its soft matchers.
inline ThrowingExpectation
softExpect(Void value,
           detail::SourceLocation where = detail::SourceLocation::current()) {
  ThrowingExpectation expectation = expect(std::move(value), where);
  expectation.setSoft(true);
  return expectation;
}

/// Run `block` with every expectation in it soft, including those of the
/// helpers it calls (on this thread).
/// @param block The code whose expectations are soft.
inline void soft(const Void &block) {
  struct Scope {
    Scope() { ++detail::softState().Depth; }
    ~Scope() { --detail::softState().Depth; }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
  } scope;
  block();
}

namespace detail {

/// Start of a result line an --isolate child writes on stdout.
inline constexpr std::string_view ChildMarker = "@@cest-child@@ ";

/// `\`, newlines and carriage returns escaped, so a message fits on one
/// marker line.
/// @param text Any text.
/// @return It escaped.
inline std::string escapeChildText(const std::string &text) {
  std::string out;
  for (const char c : text) {
    if (c == '\\')
      out += "\\\\";
    else if (c == '\n')
      out += "\\n";
    else if (c == '\r')
      out += "\\r";
    else
      out += c;
  }
  return out;
}

/// @brief Undoes escapeChildText().
/// @param text Escaped text.
/// @return The original text.
inline std::string unescapeChildText(const std::string &text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\\' || i + 1 == text.size()) {
      out += text[i];
      continue;
    }
    const char next = text[++i];
    out += next == 'n' ? '\n' : next == 'r' ? '\r' : next;
  }
  return out;
}

/// One result line: `@@cest-child@@ <status> <escaped payload>`, on a line
/// of its own.
/// @param status passed, failed, hook, snapshot, ...
/// @param payload Its data, escaped here.
/// @return The line, with a newline before and after.
inline std::string childMarker(const std::string &status,
                               const std::string &payload = std::string()) {
  return "\n" + std::string(ChildMarker) + status + " " +
         escapeChildText(payload) + "\n";
}

/// What an --isolate child reported, and the rest of its output.
struct ChildReport {
  std::string Status;  ///< passed, failed, skipped, crashed, or empty.
  std::string Message; ///< Failure message or crash name.
  /// The hooks that threw: their name and message.
  std::vector<std::pair<std::string, std::string>> HookErrors;
  std::string Output;        ///< Everything else the child printed.
  long long DurationNs = -1; ///< The test's own time, -1 = not reported.
  int Attempts = 1;          ///< Runs it took (--retries).
  std::string FirstFailure;  ///< Of a test that passed when retried.
  /// What the test's snapshots did, for the parent to record: status,
  /// file, test, name and value, separated by `\x1f`.
  std::vector<std::string> Snapshots;
  std::vector<std::string> Benchmarks; ///< See utils::encodeBenchmark.
  std::vector<std::string> HookTimes;  ///< See encodeHookTiming.
};

/// @brief `hook`, nanoseconds, file and path, separated by `\x1f`: the
/// payload of a child's "hooktime" marker.
/// @param timing A hook's duration.
/// @return The payload.
inline std::string encodeHookTiming(const reporters::HookTiming &timing) {
  return timing.Hook + '\x1f' + std::to_string(timing.Duration.count()) +
         '\x1f' + timing.File + '\x1f' + timing.Path;
}

/// @brief Undoes encodeHookTiming().
/// @param text The payload.
/// @param timing Receives the hook's duration.
/// @return False when the payload is malformed.
inline bool decodeHookTiming(const std::string &text,
                             reporters::HookTiming &timing) {
  const auto a = text.find('\x1f');
  const auto b = a == std::string::npos ? a : text.find('\x1f', a + 1);
  const auto c = b == std::string::npos ? b : text.find('\x1f', b + 1);
  if (c == std::string::npos)
    return false;
  const std::string ns = text.substr(a + 1, b - a - 1);
  if (ns.empty() || ns.find_first_not_of("0123456789") != std::string::npos)
    return false;
  timing.Hook = text.substr(0, a);
  timing.Duration = std::chrono::nanoseconds(std::stoll(ns));
  timing.File = text.substr(b + 1, c - b - 1);
  timing.Path = text.substr(c + 1);
  return true;
}

/// @brief Reads what an --isolate child or a -j worker printed.
/// @param output Its whole standard output.
/// @return Its marker lines, decoded, and the rest of its output.
inline ChildReport parseChildOutput(const std::string &output) {
  ChildReport report;
  std::size_t start = 0;
  while (start <= output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    std::string line = output.substr(start, end - start);
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.rfind(ChildMarker, 0) == 0) {
      const std::string rest = line.substr(ChildMarker.size());
      const auto space = rest.find(' ');
      const std::string status = rest.substr(0, space);
      const std::string payload =
          space == std::string::npos
              ? ""
              : unescapeChildText(rest.substr(space + 1));
      if (status == "retried") {
        const auto split = payload.find(' ');
        report.Attempts = std::atoi(payload.substr(0, split).c_str());
        report.FirstFailure =
            split == std::string::npos ? "" : payload.substr(split + 1);
      } else if (status == "snapshot") {
        report.Snapshots.push_back(payload);
      } else if (status == "bench") {
        report.Benchmarks.push_back(payload);
      } else if (status == "hooktime") {
        report.HookTimes.push_back(payload);
      } else if (status == "time") {
        report.DurationNs = std::strtoll(payload.c_str(), nullptr, 10);
      } else if (status == "begin") {
        // A -j worker's test boundary; see splitWorkerOutput.
      } else if (status == "hook") {
        const auto split = payload.find(' ');
        report.HookErrors.emplace_back(
            payload.substr(0, split),
            split == std::string::npos ? "" : payload.substr(split + 1));
      } else if (report.Status.empty() || status == "crashed" ||
                 (status == "failed" && report.Status == "passed")) {
        // A crash or a failure wins over an earlier pass (a test name
        // defined twice runs twice).
        report.Status = status;
        report.Message = payload;
      }
    } else if (!line.empty()) {
      report.Output += line + "\n";
    }
    start = end + 1;
  }
  return report;
}

/// @brief The child's own output, to append to a failure message.
/// @param output What it printed, markers excluded.
/// @return Indented lines; empty when it printed nothing.
inline std::string childOutputSuffix(const std::string &output) {
  if (output.find_first_not_of(" \t\n") == std::string::npos)
    return std::string();
  std::string out = "\n  output of the isolated process:";
  std::size_t start = 0;
  while (start < output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    out += "\n    " + output.substr(start, end - start);
    start = end + 1;
  }
  return out;
}

/// A -j worker's output, cut at its `begin <path>` lines: the text of each
/// test, in the order they ran. The errors of beforeAll and beforeEach
/// hooks go with the test that follows them; the others, with the test
/// before them.
struct WorkerOutput {
  /// The path and the text of each test that began.
  std::vector<std::pair<std::string, std::string>> Tests;
  /// Before-hook errors after the last test began: they belong to the
  /// next test, which did not begin (the worker crashed in that hook).
  std::string Trailing;
};

/// @brief Cuts a -j worker's output test by test.
/// @param output Its whole standard output.
/// @return The text of each test, and the trailing hook errors.
inline WorkerOutput splitWorkerOutput(const std::string &output) {
  WorkerOutput result;
  auto &tests = result.Tests;
  std::string pending; // Before the first test, or before-hook errors.
  const std::string begin = std::string(ChildMarker) + "begin ";
  const std::string hook = std::string(ChildMarker) + "hook before";
  std::size_t start = 0;
  while (start < output.size()) {
    std::size_t end = output.find('\n', start);
    if (end == std::string::npos)
      end = output.size();
    std::string line = output.substr(start, end - start);
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    start = end + 1;
    if (line.rfind(begin, 0) == 0) {
      tests.emplace_back(unescapeChildText(line.substr(begin.size())), pending);
      pending.clear();
    } else if (tests.empty() || line.rfind(hook, 0) == 0) {
      pending += line + "\n";
    } else {
      tests.back().second += line + "\n";
    }
  }
  if (tests.empty()) {
    result.Trailing = pending;
  } else {
    // Lines other than hook errors (output) stay with the last test.
    std::size_t at = 0;
    while (at < pending.size()) {
      std::size_t end = pending.find('\n', at);
      const std::string line = pending.substr(at, end - at + 1);
      at = end + 1;
      if (line.rfind(hook, 0) == 0)
        result.Trailing += line;
      else
        tests.back().second += line;
    }
  }
  return result;
}

/// How a test run in a child process (--isolate, -j) ended.
struct IsolatedResult {
  bool Started = true;  ///< The child process could be created.
  bool Crashed = false; ///< It died of a signal or an exception code.
  std::string Crash;    ///< The signal or exception's name.
  int ExitCode = 0;     ///< Its exit code.
  ChildReport Report;   ///< What it reported.
};

/// The only reporter of an --isolate child: one marker line per test and
/// per hook error, for the parent to read.
class ChildReporter : public reporters::IReporter {
public:
  void onFocussed() override {}
  void onRunStart(uint64_t, bool) override {}
  void onSuiteStart(const utils::Suite &, int) override {}
  void onSuiteEnd(const utils::Suite &, int) override {}
  void onTestPass(const utils::TestCase &,
                  std::chrono::nanoseconds duration) override {
    write("time", std::to_string(duration.count()));
    write("passed");
  }
  void onTestFail(const utils::TestCase &, const std::string &err,
                  std::chrono::nanoseconds duration) override {
    write("time", std::to_string(duration.count()));
    write("failed", err);
  }
  void onTestSkip(const utils::TestCase &) override { write("skipped"); }
  void onBenchmark(const utils::BenchmarkResult &result) override {
    write("bench", utils::encodeBenchmark(result));
  }
  void onHookTimed(const reporters::HookTiming &timing) override {
    write("hooktime", encodeHookTiming(timing));
  }
  void onTestRetried(const utils::TestCase &, int attempts,
                     const std::string &firstFailure) override {
    write("retried", std::to_string(attempts) + " " + firstFailure);
  }
  void onHookError(const utils::Suite &, const std::string &hookName,
                   const std::string &message) override {
    write("hook", hookName + " " + message);
  }
  void onRunEnd(int, int, int) override {}

private:
  static void write(const std::string &status,
                    const std::string &payload = std::string()) {
    std::cout << childMarker(status, payload) << std::flush;
  }
};

/// One global setup, teardown or fixture (see CEST_GLOBAL_SETUP).
struct GlobalHook {
  std::string Name; ///< For error messages: "global setup at file:line".
  std::function<void()> SetUp;    ///< May be empty.
  std::function<void()> TearDown; ///< May be empty.
};

/// @brief The registered global hooks, in registration order.
/// @return A reference to them.
inline std::vector<GlobalHook> &globalHooks() {
  static std::vector<GlobalHook> hooks;
  return hooks;
}

/// @brief The name of a global hook in error messages.
/// @param kind "global setup" or "global teardown".
/// @param file Where it is defined.
/// @param line Its line.
/// @return "<kind> at <file>:<line>".
inline std::string globalHookName(const char *kind, const char *file,
                                  int line) {
  return std::string(kind) + " at " + file + ":" + std::to_string(line);
}

/// @brief Registers a CEST_GLOBAL_SETUP.
/// @param fn Run once before the first test.
/// @param file Where it is defined.
/// @param line Its line.
/// @return True, to initialise a static.
template <typename Fn>
bool registerGlobalSetup(Fn fn, const char *file, int line) {
  globalHooks().push_back(
      {globalHookName("global setup", file, line), std::move(fn), nullptr});
  return true;
}

/// @brief Registers a CEST_GLOBAL_TEARDOWN.
/// @param fn Run once after the last test.
/// @param file Where it is defined.
/// @param line Its line.
/// @return True, to initialise a static.
template <typename Fn>
bool registerGlobalTeardown(Fn fn, const char *file, int line) {
  globalHooks().push_back(
      {globalHookName("global teardown", file, line), nullptr, std::move(fn)});
  return true;
}

/// @brief The instance of the global fixture T, while the tests run.
/// @return A reference to its slot; empty outside the run.
template <typename T> std::unique_ptr<T> &globalFixtureSlot() {
  static std::unique_ptr<T> slot;
  return slot;
}

/// @brief Registers a CEST_GLOBAL_FIXTURE(T).
/// @param name T, as written in the source.
/// @return True, to initialise a static.
template <typename T> bool registerGlobalFixture(const char *name) {
  globalHooks().push_back({std::string("global fixture ") + name,
                           [] {
                             auto &slot = globalFixtureSlot<T>();
                             slot = std::make_unique<T>();
                             try {
                               slot->setUp();
                             } catch (...) {
                               slot.reset();
                               throw;
                             }
                           },
                           [] {
                             auto &slot = globalFixtureSlot<T>();
                             if (!slot)
                               return;
                             struct Release {
                               std::unique_ptr<T> &Slot;
                               ~Release() { Slot.reset(); }
                             } release{slot};
                             slot->tearDown();
                           }});
  return true;
}

} // namespace detail

/**
 * @brief State shared by every test of the binary, set up once before the
 *        first test and torn down after the last one (see
 *        CEST_GLOBAL_FIXTURE). Override setUp and tearDown; a test reaches
 *        the instance with cest::globalFixture<T>().
 */
struct GlobalFixture {
  virtual ~GlobalFixture() = default;
  /// @brief Runs once, before the first test.
  virtual void setUp() {}
  /// @brief Runs once, after the last test.
  virtual void tearDown() {}
};

/// @brief The instance of a CEST_GLOBAL_FIXTURE(T), while the tests run.
/// @return A reference to it.
/// @throws std::logic_error Outside the run, or when T is not registered.
template <typename T> T &globalFixture() {
  static_assert(
      std::is_base_of_v<GlobalFixture, T>,
      "cest::globalFixture<T>: T must derive from cest::GlobalFixture");
  auto &slot = detail::globalFixtureSlot<T>();
  if (!slot)
    throw std::logic_error(
        "cest::globalFixture<T>(): the fixture is not set up; register it "
        "with CEST_GLOBAL_FIXTURE(T), and use it from a test or a hook");
  return *slot;
}

/**
 * @brief Registers the suites, tests and hooks, then runs them: filters,
 * order, retries, timeouts, isolation, workers, and the reporters.
 *
 * One instance per program (instance()). describe, it, the hooks and
 * main() use it; a test rarely needs it.
 */
class Runner {
public:
  /// @brief The runner of the program.
  /// @return A reference to it.
  static Runner &instance() {
    static Runner r;
    return r;
  }

  /// @brief Adds a reporter; every reporter receives every event.
  /// @param reporter The reporter.
  void addReporter(std::shared_ptr<reporters::IReporter> reporter) {
    Reporters.push_back(std::move(reporter));
  }

  /// @brief Removes every reporter.
  void clearReporters() { Reporters.clear(); }

  /// @brief Opens a describe block: what follows is registered in it.
  /// @param name The block's name.
  void beginDescribe(const std::string &name) {
    utils::Suite s;
    s.Name = name;
    s.Skipped = currentSuite().Skipped;
    Stack.push_back(std::move(s));
  }

  /// @brief Skips the open describe block (describe.skip).
  void skipSuite() { currentSuite().Skipped = true; }

  /// @brief Focuses the open describe block (describe.only).
  void focusSuite() { currentSuite().Focussed = true; }

  /// @brief Closes the open describe block.
  void endDescribe() {
    utils::Suite s = std::move(Stack.back());
    Stack.pop_back();
    currentSuite().Children.push_back(std::move(s));
  }

  /**
   * @brief Start registering the body of a TEST_SUITE.
   *
   * @param file Source file of the suite (`__FILE__`).
   * @param name The argument given to TEST_SUITE, as written in the source:
   *             `"My suite"` (quotes included) or `MySuite`. Only used to
   *             detect a name reused within one file.
   */
  void beginTestSuiteFile(const std::string &file,
                          const std::string &name = std::string()) {
    // The file's wrapper is the current suite for the whole TEST_SUITE body,
    // so an `it` or a hook written directly in it (outside any `describe`)
    // belongs to this file instead of the global Root.
    utils::Suite wrapper;
    wrapper.File = file;
    wrapper.IsTestSuiteRoot = true;
    Stack.push_back(std::move(wrapper));

    if (name.empty())
      return;
    const std::string display = unquote(name);
    if (!SeenSuiteNames.insert(file + '\n' + display).second) {
      DuplicateSuiteWarnings.push_back("TEST_SUITE(" + name +
                                       ") is defined "
                                       "more than once in " +
                                       file + "; the tests of both are merged");
    }
  }

  /// @brief Ends the body of a TEST_SUITE. Several TEST_SUITEs of one file
  /// are merged.
  void endTestSuiteFile() {
    utils::Suite wrapper = std::move(Stack.back());
    Stack.pop_back();

    utils::Suite *existing = nullptr;
    for (auto &child : Root.Children) {
      if (child.IsTestSuiteRoot && child.File == wrapper.File) {
        existing = &child;
        break;
      }
    }

    if (existing == nullptr) {
      Root.Children.push_back(std::move(wrapper));
      return;
    }

    // Several TEST_SUITEs in one file share one wrapper.
    auto append = [](auto &into, auto &from) {
      for (auto &item : from)
        into.push_back(std::move(item));
    };
    append(existing->Tests, wrapper.Tests);
    append(existing->Children, wrapper.Children);
    append(existing->BeforeAll, wrapper.BeforeAll);
    append(existing->AfterAll, wrapper.AfterAll);
    append(existing->BeforeEach, wrapper.BeforeEach);
    append(existing->AfterEach, wrapper.AfterEach);
  }

  /// @brief Registers a test (it) in the open describe block.
  /// @param name The test's name.
  /// @param function Its body.
  void addTest(const std::string &name, Void function) {
    warnIfDuplicateTest(name);
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped});
  }

  /// @brief Registers a skipped test (it.skip).
  /// @param name The test's name.
  /// @param function Its body, not run.
  void skipTest(const std::string &name, Void function) {
    warnIfDuplicateTest(name);
    currentSuite().Tests.push_back({name, function, true});
  }

  /// @brief Registers a focused test (it.only).
  /// @param name The test's name.
  /// @param function Its body.
  void focusTest(const std::string &name, Void function) {
    warnIfDuplicateTest(name);
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped, true});
  }

  /// @brief it.todo: a planned test, without a body.
  /// @param name The test's name.
  void todoTest(const std::string &name) {
    addTest(name, [] {});
    currentSuite().Tests.back().Todo = true;
  }

  /// @brief it.failing: the last test registered is expected to fail.
  void expectLastTestToFail() { currentSuite().Tests.back().ExpectFail = true; }

  /// @brief Registers a beforeAll hook in the open describe block.
  /// @param function The hook.
  void addBeforeAll(Void function) {
    currentSuite().BeforeAll.push_back(function);
  }

  /// @brief Registers a afterAll hook in the open describe block.
  /// @param function The hook.
  void addAfterAll(Void function) {
    currentSuite().AfterAll.push_back(function);
  }

  /// @brief Registers a beforeEach hook in the open describe block.
  /// @param function The hook.
  void addBeforeEach(Void function) {
    currentSuite().BeforeEach.push_back(function);
  }

  /// @brief Registers a afterEach hook in the open describe block.
  /// @param function The hook.
  void addAfterEach(Void function) {
    currentSuite().AfterEach.push_back(function);
  }

  /**
   * @brief Only run the tests whose full path matches `pattern`.
   *
   * The full path is the dotted list of enclosing `describe` names followed
   * by the test name ("outer.inner.my test"). Matching is a plain substring
   * search, or std::regex_search when `useRegex` is set. The filter is
   * applied before focus (`.only`) is resolved. Tests it excludes are not
   * reported; they are counted and passed to Reporter::onFiltered.
   *
   * @param pattern The text or regex to find in the path; empty: no filter.
   * @param useRegex Whether `pattern` is a regex.
   * @throws std::regex_error if `useRegex` is set and `pattern` is invalid.
   */
  void setFilter(const std::string &pattern, bool useRegex = false) {
    FilterPattern = pattern;
    FilterIsRegex = useRegex;
    FilterRegex = useRegex ? std::regex(pattern) : std::regex();
  }

  /**
   * @brief Run only the tests of shard `index` (1-based) out of `total`.
   *
   * A test belongs to the shard `fnv1a(path) % total + 1`, so it stays on
   * its shard when other tests are added. Applied after the filter, before
   * ordering and focus.
   *
   * @param index The shard to run.
   * @param total The number of shards; 0 turns sharding off.
   */
  void setShard(std::uint64_t index, std::uint64_t total) {
    ShardIndex = index;
    ShardTotal = total;
  }

  /// @brief The shard (1-based) of a test path out of `total`.
  /// @param path The test's full path.
  /// @param total The number of shards; not 0.
  /// @return Its shard.
  static std::uint64_t shardOf(const std::string &path, std::uint64_t total) {
    std::uint64_t hash = 14695981039346656037ULL; // FNV-1a, 64 bits
    for (const char c : path) {
      hash ^= static_cast<unsigned char>(c);
      hash *= 1099511628211ULL;
    }
    return hash % total + 1;
  }

  /**
   * @brief Run only the test whose full path is exactly `path`.
   *
   * Unlike setFilter, nothing in `path` is special: names may contain `.`,
   * `(`, `[` or spaces. Every test with that path runs (two tests can share
   * one). Tests it excludes are counted like filtered ones.
   *
   * @param path The full path; empty: every test.
   */
  void setExactTest(const std::string &path) { ExactPath = path; }

  /// One test that would run, as listTests() reports it.
  struct ListedTest {
    std::string Path;                ///< Full path: "describe.describe.it".
    std::string File;                ///< Source file of its TEST_SUITE.
    bool Skipped = false;            ///< `.skip`, or inside a skipped describe.
    bool Focused = false;            ///< Selected by focus mode (`.only`).
    bool Todo = false;               ///< `it.todo`.
    bool Failing = false;            ///< `it.failing`.
    std::vector<std::string> Tags{}; ///< Its own and inherited tags.
  };

  /**
   * @brief The tests that run() would report, in registration order, after
   *        the filter, setExactTest, focus (`.only`) and `.skip` are applied.
   *        Runs nothing: no test, no hook.
   * @return The tests, in registration order.
   */
  std::vector<ListedTest> listTests() {
    HasFocus = false;
    bool filtering = false;
    int excluded = 0;
    narrowTree(std::set<std::string>(), filtering, excluded);
    dryRun(Root);
    std::vector<ListedTest> tests;
    collectTests(Root, "", "", tests);
    return tests;
  }

  /// Print listTests() as one path per line (its tags after it, in
  /// brackets), or as JSON.
  /// @param os Where to print.
  /// @param tests From listTests().
  /// @param format Text or JSON.
  static void printTests(std::ostream &os, const std::vector<ListedTest> &tests,
                         cli::ListFormat format) {
    if (format != cli::ListFormat::Json) {
      for (const auto &t : tests) {
        os << t.Path;
        for (std::size_t j = 0; j < t.Tags.size(); ++j)
          os << (j == 0 ? "  [" : ", ") << t.Tags[j];
        os << (t.Tags.empty() ? "\n" : "]\n");
      }
      return;
    }
    os << "{\"tests\": [";
    for (std::size_t i = 0; i < tests.size(); ++i) {
      const auto &t = tests[i];
      os << (i == 0 ? "\n" : ",\n") << "  {\"path\": \""
         << detail::jsonEscape(t.Path) << "\", \"file\": \""
         << detail::jsonEscape(t.File)
         << "\", \"skipped\": " << (t.Skipped ? "true" : "false")
         << ", \"focused\": " << (t.Focused ? "true" : "false")
         << ", \"todo\": " << (t.Todo ? "true" : "false")
         << ", \"failing\": " << (t.Failing ? "true" : "false")
         << ", \"tags\": [";
      for (std::size_t j = 0; j < t.Tags.size(); ++j)
        os << (j == 0 ? "\"" : ", \"") << detail::jsonEscape(t.Tags[j]) << '"';
      os << "]}";
    }
    os << (tests.empty() ? "" : "\n") << "]}\n";
  }

  /**
   * @brief Shuffle the order of sibling tests, sibling describe blocks and
   *        hooks of the same kind. The same seed gives the same order.
   *
   * Hooks keep their meaning: beforeAll / afterAll / beforeEach / afterEach
   * still wrap the tests they belong to, only the order *among hooks of the
   * same kind in one suite* changes. Off by default when you call run()
   * yourself; run(argc, argv) turns it on unless `--no-random` is passed.
   *
   * @param enabled Whether to shuffle.
   * @param seed Seed to use. Without one, a fresh seed is generated and
   *             reported through Reporter::onRandomSeed.
   */
  void setRandomOrder(bool enabled,
                      std::optional<std::uint64_t> seed = std::nullopt) {
    RandomOrder = enabled;
    RandomSeed = seed;
  }

  /**
   * @brief Remember which tests failed in `directory`, and optionally run
   *        them first.
   *
   * After every run the failures are written to
   * `<directory>/last-failures.txt`. With `failedFirst`, tests that failed
   * last time run before the others (at every level of the describe tree, so
   * hooks keep wrapping their own tests). With `failedOnly`, only those
   * tests run.
   *
   * @param directory Where the cache is kept (`--cache-path`).
   * @param failedFirst `--failed-first`.
   * @param failedOnly `--failed-first-only`.
   */
  void setFailureCache(const std::string &directory, bool failedFirst = false,
                       bool failedOnly = false) {
    UseCache = true;
    CacheDirectory = directory;
    FailedFirst = failedFirst || failedOnly;
    FailedOnly = failedOnly;
  }

  /// Exit codes returned by run().
  enum ExitCode : int {
    ExitOk = 0,         ///< Every test passed.
    ExitTestFailed = 1, ///< At least one test failed.
    ExitNothingRan = 2, ///< Bad command line, or the filter matched nothing.
    ExitHookThrew = 3,  ///< A hook threw and no test failed.
    ExitCrashed = 4,    ///< A test or hook crashed (signal, exception).
  };

  /// Run every test in its own child process (`--isolate`): the binary is
  /// run again with `--exact=<path>`, so a crash fails that test only.
  /// @param isolate Whether to isolate.
  void setIsolate(bool isolate) { Isolate = isolate; }

  /// @brief -u: rewrite mismatching snapshots and remove obsolete ones.
  /// @param update Whether to update.
  void setUpdateSnapshots(bool update) { UpdateSnapshots = update; }

  /// @brief --ci: a missing snapshot fails instead of being written.
  /// @param ci Whether new snapshots fail.
  void setSnapshotCi(bool ci) { SnapshotCi = ci; }

  /// @brief See detail::matchSnapshot.
  /// @param value The printed value.
  /// @param name The snapshot's name; empty numbers it.
  /// @param where The `expect()` call.
  /// @return The details of a failure, or nothing.
  std::optional<std::string>
  matchSnapshot(const std::string &value, const std::string &name,
                const detail::SourceLocation &where) {
    if (CurrentTest == nullptr)
      return std::string("toMatchSnapshot() only works inside a test");
    std::string source = where.file_name();
    if (source.empty() && !FileStack.empty())
      source = FileStack.back();
    if (source.empty())
      return std::string("toMatchSnapshot() could not tell the test's "
                         "source file");
    const std::string file =
        utils::snapshotPathFor(source, SnapshotDirectory).generic_string();
    const utils::SnapshotKey key{
        CurrentTestPath,
        name.empty() ? std::to_string(++SnapshotCounter) : name};
    SnapshotFileState &state = snapshotFile(file);
    if (!state.Error.empty())
      return "cannot read the snapshots: " + state.Error;

    std::string status;
    std::optional<std::string> failure;
    const auto found = state.Entries.find(key);
    const std::string described =
        "snapshot \"" + key.second + "\" of \"" + key.first + "\"";
    if (found != state.Entries.end() && found->second == value) {
      status = "passed";
    } else if (found != state.Entries.end()) {
      if (UpdateSnapshots) {
        status = "updated";
      } else {
        status = "failed";
        std::string details =
            described + " does not match " + file + "\n  - snapshot: " +
            detail::truncateValue(detail::escapeForDiff(found->second), 200) +
            "\n  + received: " +
            detail::truncateValue(detail::escapeForDiff(value), 200);
        const std::string diff = detail::stringDiff(value, found->second);
        if (!diff.empty())
          details += "\n  " + diff;
        failure = details + "\n  --update-snapshots (-u) rewrites it";
      }
    } else if (SnapshotCi && !UpdateSnapshots) {
      status = "failed";
      failure = described + " is not in " + file +
                "; with --ci, new snapshots are not written";
    } else {
      status = "written";
    }

    applySnapshot(status, file, key, value);
    if (IsolatedChild) {
      const char separator = '\x1f';
      std::cout << detail::childMarker("snapshot", status + separator + file +
                                                       separator + key.first +
                                                       separator + key.second +
                                                       separator + value)
                << std::flush;
    }
    return failure;
  }

  /// @brief -j: run the tests in `jobs` worker processes (1 = in this
  /// process).
  /// @param jobs The number of workers.
  void setJobs(long long jobs) { Jobs = jobs < 1 ? 1 : jobs; }

  /// @brief The running test, for death tests, benchmarks and forAll.
  /// @return Its full path; empty outside a test.
  const std::string &currentTestPath() const { return CurrentTestPath; }

  /// @brief --benchmark: run the cest::bench measurements (skipped
  /// otherwise).
  /// @param enabled Whether to measure.
  /// @param samples Samples per benchmark (`--benchmark-samples`).
  void setBenchmarks(bool enabled, int samples = 100) {
    Benchmarks = enabled;
    BenchmarkSamples = samples > 0 ? samples : 100;
  }
  /// @brief Whether cest::bench measures.
  /// @return True with --benchmark.
  bool benchmarksEnabled() const { return Benchmarks; }
  /// @brief Samples per benchmark.
  /// @return 100 unless --benchmark-samples says otherwise.
  int benchmarkSamples() const { return BenchmarkSamples; }

  /// @brief Give a cest::bench result to the reporters.
  /// @param result The measurement.
  void reportBenchmark(const utils::BenchmarkResult &result) {
    for (const auto &r : Reporters)
      r->onBenchmark(result);
  }

  /// The seed of cest::forAll: --seed when given, else the run's random
  /// seed, else one drawn for the run.
  /// @return The seed.
  std::uint64_t propertySeed() const { return PropertySeed; }

  /// Cases per cest::forAll call without its own count
  /// (`--property-cases`, 100 by default).
  /// @return The count.
  int propertyCases() const { return PropertyCases; }
  /// @brief `--property-cases`.
  /// @param cases Cases per forAll call; 0 or less means 100.
  void setPropertyCases(int cases) { PropertyCases = cases > 0 ? cases : 100; }

  /// Numbers the cest::forAll calls of the running test, so that each one
  /// gets its own inputs.
  /// @return The call's number in the test, from 0.
  std::uint64_t nextPropertyCall() { return PropertyCall++; }
  /// @brief Whether a test is running.
  /// @return True inside a test.
  bool inTest() const { return CurrentTest != nullptr; }
  /// @brief Numbers the death expectations of the running test.
  /// @return The expectation's number, from 1.
  long long nextDeathIndex() { return ++DeathCounter; }
  /// @brief The death expectation a `--cest-death-child=<n>` process runs
  /// (Windows).
  /// @return n; 0 in any other process.
  long long deathChildIndex() const { return DeathChild; }
  /// @brief The test binary, to run it again as a child.
  /// @return Its path.
  const std::string &executable() {
    if (Executable.empty())
      Executable = utils::currentExecutable();
    return Executable;
  }

  /// Timeout of the tests that set none, and whose describes set none
  /// (`--timeout=<ms>`).
  /// @param timeout The timeout; 0 = none.
  void setDefaultTimeout(std::chrono::milliseconds timeout) {
    DefaultTimeout = timeout;
  }

  /**
   * @brief Leave out the tests whose full path matches `pattern`, with the
   *        same matching as setFilter. Applied after the filter.
   * @param pattern The text or regex to find in the path; empty: none.
   * @param useRegex Whether `pattern` is a regex.
   * @throws std::regex_error if `useRegex` is set and `pattern` is invalid.
   */
  void setExclude(const std::string &pattern, bool useRegex = false) {
    ExcludePattern = pattern;
    ExcludeRegex = useRegex ? std::regex(pattern) : std::regex();
    ExcludeIsRegex = useRegex;
  }

  /// --tag / --exclude-tag: run only the tests with one of `included`
  /// (when not empty), and none of `excluded`.
  /// @param included The tags of which a test needs one.
  /// @param excluded The tags a test must not have.
  void setTagFilter(std::vector<std::string> included,
                    std::vector<std::string> excluded) {
    IncludedTags = std::move(included);
    ExcludedTags = std::move(excluded);
  }

  /// @brief cest::setTags: tags of the describe being registered.
  /// @param tags Added to its own.
  void addSuiteTags(const std::vector<std::string> &tags) {
    auto &own = currentSuite().Tags;
    own.insert(own.end(), tags.begin(), tags.end());
  }

  /// @brief The `DetectLeaks` option of the test registered last.
  /// @param detect Its choice; nothing follows --detect-leaks.
  void setLastTestLeakCheck(std::optional<bool> detect) {
    currentSuite().Tests.back().DetectLeaks = detect;
  }

  /// Check every test for memory leaks (--detect-leaks), unless it says
  /// otherwise. Needs CEST_LEAK_DETECTION in one source file.
  /// @param detect Whether to check.
  void setDetectLeaks(bool detect) { DetectLeaks = detect; }

  /// @brief The tags of the test registered last.
  /// @param tags Added to its own.
  void setLastTestTags(const std::vector<std::string> &tags) {
    auto &own = currentSuite().Tests.back().Tags;
    own.insert(own.end(), tags.begin(), tags.end());
  }

  /// @brief cest::setTimeout: the default timeout of the describe being
  /// registered.
  /// @param timeout The timeout; 0 = none.
  void setSuiteTimeout(std::chrono::milliseconds timeout) {
    currentSuite().Timeout = timeout;
  }

  /// @brief The retries of the test registered last (it(name, fn,
  /// options)).
  /// @param retries How many times it runs again after a failure.
  void setLastTestRetries(int retries) {
    currentSuite().Tests.back().Retries = retries;
  }

  /// @brief The running test's timeout.
  /// @return It; 0 = none.
  std::chrono::milliseconds currentTimeout() const { return CurrentTimeout; }

  /// @brief --retries: retries of the tests that set none.
  /// @param retries How many times a failing test runs again.
  void setRetries(int retries) { DefaultRetries = retries; }

  /// @brief --bail: stop after `failures` failed tests.
  /// @param failures The count; 0 = never stop.
  void setBail(long long failures) { BailAfter = failures; }

  /// @brief The timeout of the test registered last.
  /// @param timeout The timeout; 0 = none.
  void setLastTestTimeout(std::chrono::milliseconds timeout) {
    currentSuite().Tests.back().Timeout = timeout;
  }

  /**
   * @brief Run with command-line options (see cest/cli.hpp for the flags).
   * @param argc The argument count, the program name included.
   * @param argv The arguments, in UTF-8.
   * @return See ExitCode.
   */
  int run(int argc, const char *const *argv) {
    const cli::Options opts = cli::parse(argc, argv);

    if (opts.Help) {
      std::cout << cli::usage();
      return 0;
    }
    if (!opts.Error.empty()) {
      std::cerr << "cest: " << opts.Error << "\n\n" << cli::usage();
      return ExitNothingRan;
    }

    if (!opts.Exact.empty())
      setExactTest(opts.Exact);
    setShard(opts.ShardIndex, opts.ShardTotal);

    if (!opts.Filter.empty()) {
      try {
        setFilter(opts.Filter, opts.Regex);
      } catch (const std::regex_error &e) {
        std::cerr << "cest: invalid regular expression '" << opts.Filter
                  << "': " << e.what() << "\n";
        return ExitNothingRan;
      }
    }
    if (!opts.Exclude.empty()) {
      try {
        setExclude(opts.Exclude, opts.Regex);
      } catch (const std::regex_error &e) {
        std::cerr << "cest: invalid regular expression '" << opts.Exclude
                  << "': " << e.what() << "\n";
        return ExitNothingRan;
      }
    }
    setTagFilter(opts.Tags, opts.ExcludedTags);

    if (opts.List != cli::ListFormat::None) {
      const bool narrowed = !opts.Filter.empty() || !opts.Exact.empty() ||
                            !opts.Exclude.empty() || !opts.Tags.empty() ||
                            !opts.ExcludedTags.empty();
      const auto tests = listTests();
      printTests(std::cout, tests, opts.List);
      if (EmptyShard)
        std::cerr << "cest: shard " << ShardIndex << "/" << ShardTotal
                  << " has no tests; the other shards run them\n";
      // An empty shard is not an error: the other shards have the tests.
      return narrowed && tests.empty() && !EmptyShard ? ExitNothingRan : ExitOk;
    }

    setRandomOrder(opts.Randomize,
                   opts.HasSeed ? std::optional(opts.Seed) : std::nullopt);
    if (!opts.NoCache)
      setFailureCache(opts.CachePath, opts.FailedFirst, opts.FailedFirstOnly);

    Isolate = opts.Isolate;
    IsolatedChild = opts.IsolatedChild;
    Worker = opts.Worker;
    DefaultRetries = static_cast<int>(opts.Retries);
    DetectLeaks = opts.DetectLeaks;
    setBenchmarks(opts.Benchmark, static_cast<int>(opts.BenchmarkSamples));
    setPropertyCases(static_cast<int>(opts.PropertyCases));
    FixedPropertySeed = opts.PropertySeed;
    BailAfter = opts.Bail;
    UpdateSnapshots = opts.UpdateSnapshots;
    SnapshotCi = opts.Ci;
    SnapshotDirectory = opts.SnapshotDir;
    if (opts.Jobs == 0) {
      setJobs(static_cast<long long>(std::thread::hardware_concurrency()));
    } else {
      setJobs(opts.Jobs);
    }
    DeathChild = opts.DeathChild;
    if (DeathChild > 0) {
      // Run only up to the requested expectation; report nothing else.
      clearReporters();
      addReporter(std::make_shared<detail::ChildReporter>());
      return run();
    }
    DefaultTimeout = std::chrono::milliseconds(opts.TimeoutMs);
    if (IsolatedChild) {
      if (Worker) {
        // The -j parent writes the paths of this worker's tests on stdin.
        std::string line;
        while (std::getline(std::cin, line)) {
          if (!line.empty() && line.back() == '\r')
            line.pop_back();
          if (!line.empty())
            WorkerPaths.insert(line);
        }
      }
      // Report to the --isolate parent only; see ChildReporter.
      clearReporters();
      addReporter(std::make_shared<detail::ChildReporter>());
      return run();
    }

    clearReporters();
    std::vector<cli::ReporterSpec> specs = opts.Reporters;
    if (specs.empty())
      specs.push_back(cli::ReporterSpec{"console", ""});

    bool hasSummary = false;
    for (const auto &spec : specs) {
      if (spec.Kind == "console" && opts.SummaryOnly) {
        if (!hasSummary)
          addReporter(std::make_shared<reporters::SummaryReporter>());
        hasSummary = true;
        continue;
      }
      if (spec.Kind == "junit") {
        const std::string &explicitPath = spec.Path;
        const std::string path = !explicitPath.empty()  ? explicitPath
                                 : !opts.Output.empty() ? opts.Output
                                                        : "results.xml";
        addReporter(std::make_shared<reporters::JUnitReporter>(path));
        continue;
      }
      if (spec.Kind == "github") {
        addReporter(std::make_shared<reporters::GitHubReporter>(spec.Path));
        continue;
      }
      if (spec.Kind == "json") {
        addReporter(std::make_shared<reporters::JsonReporter>(spec.Path));
        continue;
      }
      if (spec.Kind == "tap") {
        addReporter(std::make_shared<reporters::TapReporter>(spec.Path));
        continue;
      }
      auto console = std::make_shared<reporters::ConsoleReporter>();
      console->setSlowThreshold(
          std::chrono::milliseconds(opts.SlowThresholdMs));
      console->setSlowest(static_cast<std::size_t>(opts.Slowest));
      addReporter(console);
    }
    if (opts.SummaryOnly && !hasSummary)
      addReporter(std::make_shared<reporters::SummaryReporter>());

    if (opts.Repeat <= 1)
      return run();
    return runRepeatedly(opts.Repeat);
  }

  /// --repeat: run the tests `times` times, each with a new seed unless
  /// --seed fixes it.
  /// @param times The number of runs.
  /// @return The first failing run's exit code, or ExitOk.
  int runRepeatedly(long long times) {
    int result = ExitOk;
    std::vector<long long> failedRuns;
    long long done = 0;
    for (long long i = 1; i <= times; ++i) {
      std::cout << "\ncest: run " << i << " of " << times << "\n" << std::flush;
      const int code = run();
      ++done;
      if (code != ExitOk) {
        failedRuns.push_back(i);
        if (result == ExitOk)
          result = code;
      }
      if (bailed())
        break;
    }
    std::cout << "\ncest: " << done << " run(s), ";
    if (failedRuns.empty()) {
      std::cout << "all passed\n";
    } else {
      std::cout << failedRuns.size() << " failed (run";
      for (std::size_t i = 0; i < failedRuns.size(); ++i)
        std::cout << (i == 0 ? " " : ", ") << failedRuns[i];
      std::cout << ")\n";
    }
    std::cout << std::flush;
    return result;
  }

  /// @return See ExitCode.
  int run() {
    if (Reporters.empty()) {
      Reporters.push_back(std::make_shared<reporters::ConsoleReporter>());
    }

    Passed = Failed = Skipped = Todo = 0;
    HookErrorCount = 0;
    HasFocus = false;
    GlobalStarted = GlobalFailed = false;
    GlobalReached = 0;

    for (const auto &warning : DuplicateSuiteWarnings)
      std::cerr << "cest: warning: " << warning << '\n';
    DuplicateSuiteWarnings.clear();

    RanPaths.clear();
    FailedPaths.clear();
    PathStack.clear();

    // What failed last time (only read when the cache is in use).
    std::vector<std::string> previousFailures;
    if (UseCache) {
      std::string warning;
      previousFailures = utils::FailureCache(CacheDirectory).load(warning);
      if (!warning.empty())
        std::cerr << "cest: warning: " << warning << ", ignoring it\n";
    }
    const std::set<std::string> failedBefore(previousFailures.begin(),
                                             previousFailures.end());

    // 1. Filter / exact / failed-only, 2. order, 3. focus (dryRun).
    bool filtering = false;
    int excluded = 0;
    // Before narrowing: a snapshot of a test that exists but does not run
    // is not obsolete.
    AllTestPaths.clear();
    TestFiles.clear();
    collectAllTests(Root, "");
    SnapshotFiles.clear();
    SnapshotCounts = utils::SnapshotSummary();
    narrowTree(failedBefore, filtering, excluded);

    std::uint64_t seed = 0;
    std::unique_ptr<utils::Shuffler> shuffler;
    if (RandomOrder) {
      seed = RandomSeed ? *RandomSeed : utils::makeRandomSeed();
      shuffler = std::make_unique<utils::Shuffler>(seed);
    }
    PropertySeed = FixedPropertySeed ? *FixedPropertySeed
                   : RandomSeed      ? *RandomSeed
                   : RandomOrder     ? seed
                                     : utils::makeRandomSeed();
    if (shuffler || (FailedFirst && !failedBefore.empty()))
      orderTree(Root, "", FailedFirst ? failedBefore : std::set<std::string>(),
                shuffler.get());

    dryRun(Root);

    for (const auto &r : Reporters)
      r->onRunStart(seed, /*passed=*/true);

    if (RandomOrder) {
      for (const auto &r : Reporters)
        r->onRandomSeed(seed);
    }

    if (HasFocus) {
      for (const auto &r : Reporters)
        r->onFocussed();
    }

    PreviousFailures = previousFailures;
    Parallel = Jobs > 1 && !IsolatedChild;
    if ((Isolate || Parallel) && Executable.empty())
      Executable = utils::currentExecutable();
    const bool savedIsolate = Isolate;
    if (Parallel) {
      // The workers run the hooks and the tests; this process reports.
      Isolate = true;
      startWorkers();
    }
    {
      // A death child lets a crash end it, for the parent to see.
      std::optional<utils::CrashHandler> crashHandler;
      if (DeathChild == 0)
        crashHandler.emplace(&Runner::onCrash, this);
      // In the --isolate parent, the children time their own tests.
      const bool watch = !Isolate && hasTimeouts(Root);
      if (watch)
        startWatchdog();
      runSuite(Root, 0, {}, {});
      if (watch)
        stopWatchdog();
    }
    if (Parallel) {
      if (bailed()) {
        // Give no more tests to the workers; wait for the running ones.
        std::lock_guard<std::mutex> lock(WorkerMutex);
        WorkQueue.clear();
      }
      joinWorkers();
      Isolate = savedIsolate;
    }
    const bool globalTeardownOk = runGlobalTeardown();
    if (bailed())
      std::cerr << "cest: stopped after " << Failed
                << " failed test(s) (--bail)\n";

    if (filtering) {
      for (const auto &r : Reporters)
        r->onFiltered(excluded);
    }

    finishSnapshots();

    for (const auto &r : Reporters)
      r->onRunEnd(Passed, Failed, Skipped);

    if (UseCache) {
      std::string error;
      const auto next =
          utils::FailureCache::merge(previousFailures, RanPaths, FailedPaths);
      if (!utils::FailureCache(CacheDirectory).save(next, error))
        std::cerr << "cest: warning: " << error << "\n";
    }

    if (GlobalFailed)
      return ExitHookThrew;
    if (Failed > 0)
      return ExitTestFailed;
    if (HookErrorCount > 0 || !globalTeardownOk)
      return ExitHookThrew;
    if (EmptyShard) {
      std::cerr << "cest: shard " << ShardIndex << "/" << ShardTotal
                << " has no tests; the other shards run them\n";
      return ExitOk;
    }
    if (filtering && Passed + Skipped + Todo == 0)
      return ExitNothingRan;
    return ExitOk;
  }

private:
  bool RandomOrder = false;
  std::optional<std::uint64_t> RandomSeed;

  bool UseCache = false;
  std::string CacheDirectory;
  bool FailedFirst = false;
  bool FailedOnly = false;

  std::set<std::string> RanPaths;       ///< Tests executed in this run.
  std::vector<std::string> FailedPaths; ///< Tests that failed in this run.
  std::vector<std::string> PathStack;   ///< Names of the suites being run.

  std::string FilterPattern;
  std::string ExactPath;
  std::uint64_t ShardIndex = 0;
  std::uint64_t ShardTotal = 0;
  /// Set by narrowTree: tests were left after the filter, and none of them
  /// is in this shard.
  bool EmptyShard = false;
  bool FilterIsRegex = false;
  std::regex FilterRegex;
  std::string ExcludePattern; ///< --exclude.
  bool ExcludeIsRegex = false;
  std::regex ExcludeRegex;
  std::vector<std::string> IncludedTags; ///< --tag.
  std::vector<std::string> ExcludedTags; ///< --exclude-tag.

  utils::Suite Root;
  std::vector<utils::Suite> Stack;
  std::vector<std::shared_ptr<reporters::IReporter>> Reporters;
  std::set<std::string> SeenSuiteNames;
  std::vector<std::string> DuplicateSuiteWarnings;

  /// `"My suite"` -> `My suite`; anything else is returned unchanged.
  static std::string unquote(const std::string &text) {
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
      return text.substr(1, text.size() - 2);
    return text;
  }

  int Passed = 0, Failed = 0, Skipped = 0;
  int Todo = 0; ///< it.todo tests: reported, not counted as skipped.
  int HookErrorCount = 0;

  bool Isolate = false;     ///< --isolate: run each test in a child.
  int DefaultRetries = 0;   ///< --retries.
  bool DetectLeaks = false; ///< --detect-leaks.
  bool LeakWarningShown = false;
  /// The running test's timeout, 0 = none (see detail::asyncWaitLimit).
  std::chrono::milliseconds CurrentTimeout{0};
  long long BailAfter = 0; ///< --bail, 0 = never stop early.
  // Snapshots: the options, the files read so far, and what they did.
  struct SnapshotFileState {
    utils::SnapshotEntries Entries;
    std::set<utils::SnapshotKey> Used;
    bool Dirty = false;
    std::string Error; ///< Could not be read: neither used nor written.
  };
  bool UpdateSnapshots = false;
  bool SnapshotCi = false;
  std::string SnapshotDirectory; ///< --snapshot-dir, empty = by the tests.
  long long SnapshotCounter = 0; ///< Unnamed snapshots of the running test.
  std::map<std::string, SnapshotFileState> SnapshotFiles;
  utils::SnapshotSummary SnapshotCounts;
  std::set<std::string> AllTestPaths; ///< Every test, before narrowing.
  std::set<std::string> TestFiles;    ///< The source files of TEST_SUITEs.
  std::vector<std::string> FileStack; ///< Of the suites being run.
  long long Jobs = 1;                 ///< -j: worker processes.
  bool Parallel = false;              ///< This run uses -j workers.
  bool Worker = false;                ///< This process is a -j worker.
  bool GlobalStarted = false;         ///< The global setups were run, this run.
  bool GlobalFailed = false;          ///< One of them threw: no test runs.
  std::size_t GlobalReached = 0;      ///< Entries whose setup succeeded.
  std::set<std::string> WorkerPaths;  ///< The tests a worker runs.
  // -j: the chunks of tests not yet given to a worker, the results, and
  // the threads that each wait for one worker process at a time.
  std::deque<std::vector<std::string>> WorkQueue;
  std::set<std::string> ScheduledPaths;
  std::map<std::string, detail::IsolatedResult> WorkerResults;
  std::mutex WorkerMutex;
  std::condition_variable WorkerDone;
  std::vector<std::thread> WorkerThreads;
  bool IsolatedChild = false; ///< This process is such a child.
  std::string Executable;     ///< This binary, run again by --isolate.
  long long DeathChild = 0;   ///< --cest-death-child=<n>, 0 = no.
  long long DeathCounter = 0; ///< Death expectations of the running test.

  // What is running, for the crash report.
  const utils::TestCase *CurrentTest = nullptr;
  std::string CurrentTestPath;
  std::uint64_t PropertySeed = 0;
  bool Benchmarks = false;
  int BenchmarkSamples = 100;
  std::optional<std::uint64_t> FixedPropertySeed; ///< From the parent.
  int PropertyCases = 100;
  std::uint64_t PropertyCall = 0;
  std::chrono::steady_clock::time_point CurrentStart;
  const utils::Suite *CurrentHookSuite = nullptr;
  std::string CurrentHook;
  std::vector<std::pair<const utils::Suite *, int>> OpenSuites;

  // Timeouts: the effective timeout of each open suite, and the watchdog.
  std::chrono::milliseconds DefaultTimeout{0};
  std::vector<std::chrono::milliseconds> SuiteTimeouts;
  /// Never destroyed while it runs: a test (or a death test's child) that
  /// calls exit() would otherwise destroy a joinable std::thread, which
  /// calls std::terminate. Deleted by stopWatchdog, after the join.
  std::thread *Watchdog = nullptr;
  /// Never destroyed either. In a forked death test child, the watchdog's
  /// wait is still registered on the condition variable but its thread is
  /// gone, and glibc's pthread_cond_destroy waits for it forever.
  std::mutex &WatchMutex = *new std::mutex;
  std::condition_variable &WatchChanged = *new std::condition_variable;
  bool WatchArmed = false;
  bool WatchStop = false;
  std::chrono::steady_clock::time_point WatchDeadline;
  std::chrono::milliseconds WatchLimit{0};
  std::vector<std::string> PreviousFailures;
  bool HasFocus = false;

  Runner() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
  }

  utils::Suite &currentSuite() { return Stack.empty() ? Root : Stack.back(); }

  /// Two tests with one name in one describe share a path: --filter,
  /// --exact and the failure cache cannot tell them apart. Both still run;
  /// the warning is printed when the run starts.
  void warnIfDuplicateTest(const std::string &name) {
    const auto &tests = currentSuite().Tests;
    const bool seen = std::any_of(
        tests.begin(), tests.end(),
        [&name](const utils::TestCase &t) { return t.Name == name; });
    if (!seen)
      return;
    std::string path;
    std::string file;
    for (const auto &s : Stack) {
      path = utils::joinTestPath(path, s.Name);
      if (!s.File.empty())
        file = s.File;
    }
    path = utils::joinTestPath(path, name);
    DuplicateSuiteWarnings.push_back(
        "test \"" + path + "\" is defined more than once" +
        (file.empty() ? std::string() : " in " + file) +
        "; both run, but --filter, --exact and the failure cache cannot "
        "tell them apart");
  }

  using HookList = std::vector<Void>;

  /// The message reporters receive for a failed assertion: what failed, then
  /// `at <file>:<line>` on its own line when the location is known.
  static std::string failureMessage(const AssertionError &error) {
    return withLocation(error.what(), error.where());
  }

  static std::string withLocation(const std::string &text,
                                  const detail::SourceLocation &where) {
    std::string message = text;
    if (detail::hasLocation(where)) {
      message += "\nat ";
      message += where.file_name();
      message += ':';
      message += std::to_string(where.line());
    }
    return message;
  }

  /// The soft failures of a test, then its hard failure if any: alone, as
  /// a plain failure, or numbered under "N assertions failed".
  static std::string
  softFailureMessage(const std::vector<detail::SoftFailure> &failures,
                     const std::string &hardFailure) {
    std::vector<std::string> messages;
    for (const auto &f : failures)
      messages.push_back(withLocation(f.Message, f.Where));
    if (!hardFailure.empty())
      messages.push_back(hardFailure);
    if (messages.size() == 1)
      return messages.front();
    std::string out = std::to_string(messages.size()) + " assertions failed";
    for (std::size_t i = 0; i < messages.size(); ++i) {
      const std::string number = std::to_string(i + 1) + ") ";
      std::string body = messages[i];
      std::string indented;
      std::size_t start = 0;
      bool first = true;
      while (start <= body.size()) {
        std::size_t end = body.find('\n', start);
        if (end == std::string::npos)
          end = body.size();
        indented += (first ? number : std::string(number.size(), ' ')) +
                    body.substr(start, end - start) + "\n";
        first = false;
        start = end + 1;
      }
      indented.pop_back();
      out += "\n" + indented;
    }
    return out;
  }

  /// Run every hook in `hooks`. If any throw, dispatch onHookError to all
  /// reporters and return false. The first failure's message is written to
  /// `errOut`.
  /// Whether to check `t` for leaks; warns once when asked for without
  /// CEST_LEAK_DETECTION.
  bool leakCheckFor(const utils::TestCase &t) {
    const bool wanted = t.DetectLeaks ? *t.DetectLeaks : DetectLeaks;
    if (!wanted)
      return false;
    const auto &counters = detail::GLeakCounters;
    if (counters.Installed.load(std::memory_order_relaxed))
      return true;
    if (!LeakWarningShown) {
      LeakWarningShown = true;
      std::cerr << "cest: warning: leak detection is off: "
                << (counters.UnderSanitizer.load(std::memory_order_relaxed)
                        ? "built with a sanitizer that replaces operator "
                          "new (AddressSanitizer reports leaks itself)"
                        : "define CEST_LEAK_DETECTION in one source file "
                          "before including cest.hpp")
                << "\n";
    }
    return false;
  }

  /// What a global setup or teardown threw.
  static std::string thrownMessage() {
    try {
      throw;
    } catch (const AssertionError &e) {
      return failureMessage(e);
    } catch (const std::exception &e) {
      return e.what();
    } catch (...) {
      return "unknown throw";
    }
  }

  /// Run the global setups, once per run, before the first hook or test
  /// that runs in this process. False when one threw: then no test runs.
  bool ensureGlobalSetup() {
    if (GlobalStarted)
      return !GlobalFailed;
    GlobalStarted = true;
    const auto &hooks = detail::globalHooks();
    for (GlobalReached = 0; GlobalReached < hooks.size(); ++GlobalReached) {
      const auto &hook = hooks[GlobalReached];
      if (!hook.SetUp)
        continue;
      try {
        hook.SetUp();
      } catch (...) {
        std::cerr << "cest: " << hook.Name << " failed: " << thrownMessage()
                  << "\ncest: no test was run\n"
                  << std::flush;
        GlobalFailed = true;
        return false;
      }
    }
    return true;
  }

  /// The teardowns of the entries whose setup succeeded, in reverse order.
  /// False when one threw.
  bool runGlobalTeardown() {
    if (!GlobalStarted)
      return true;
    bool ok = true;
    const auto &hooks = detail::globalHooks();
    for (std::size_t i = GlobalReached; i-- > 0;) {
      if (!hooks[i].TearDown)
        continue;
      try {
        hooks[i].TearDown();
      } catch (...) {
        std::cerr << "cest: " << hooks[i].Name
                  << " failed in its teardown: " << thrownMessage() << "\n"
                  << std::flush;
        ok = false;
      }
    }
    GlobalStarted = false;
    return ok;
  }

  bool runHooks(const HookList &hooks, const utils::Suite &owner,
                const std::string &hookName, std::string &errOut) {
    bool ok = true;
    for (const auto &h : hooks) {
      try {
        h();
      } catch (const AssertionError &e) {
        std::string msg = failureMessage(e);
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      } catch (const std::exception &e) {
        std::string msg = e.what();
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      } catch (...) {
        std::string msg = "unknown throw";
        if (ok)
          errOut = hookName + " threw: " + msg;
        for (const auto &r : Reporters)
          r->onHookError(owner, hookName, msg);
        ok = false;
        ++HookErrorCount;
      }
    }
    return ok;
  }

  /// runHooks for the beforeAll or afterAll hooks of `owner`, then give
  /// the time they took to the reporters (for --slowest).
  void runTimedHooks(const HookList &hooks, const utils::Suite &owner,
                     const std::string &hookName, std::string &errOut) {
    if (hooks.empty())
      return;
    const auto start = std::chrono::steady_clock::now();
    runHooks(hooks, owner, hookName, errOut);
    reportHookTiming({hookName, currentPath(),
                      FileStack.empty() ? std::string() : FileStack.back(),
                      std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::steady_clock::now() - start)});
  }

  void reportHookTiming(const reporters::HookTiming &timing) {
    for (const auto &r : Reporters)
      r->onHookTimed(timing);
  }

  void runSuite(const utils::Suite &s, int depth, HookList inheritedBeforeEach,
                HookList inheritedAfterEach) {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant) {
      return;
    }
    if (bailed() || GlobalFailed)
      return;

    // Notify reporters that we're entering this suite. The synthetic Root
    // suite (no name, no IsTestSuiteRoot) is silent — we don't fire events
    // for it because reporters don't need to know about it.
    bool isReportable = !s.Name.empty() || s.IsTestSuiteRoot;
    if (isReportable) {
      for (const auto &r : Reporters)
        r->onSuiteStart(s, depth);
      OpenSuites.emplace_back(&s, depth);
    }

    PathStack.push_back(s.Name);
    if (!s.File.empty())
      FileStack.push_back(s.File);
    SuiteTimeouts.push_back(s.Timeout.count() > 0   ? s.Timeout
                            : SuiteTimeouts.empty() ? DefaultTimeout
                                                    : SuiteTimeouts.back());

    int childDepth = isReportable ? depth + 1 : depth;
    // The IsTestSuiteRoot wrapper is transparent to indentation: its children
    // appear at the same logical depth as if the wrapper didn't exist.
    if (s.IsTestSuiteRoot)
      childDepth = depth;

    // beforeAll. With --isolate, hooks run in each child instead.
    std::string hookErr;
    if (!s.Skipped && !Isolate &&
        (s.BeforeAll.empty() || ensureGlobalSetup())) {
      CurrentHookSuite = &s;
      CurrentHook = "beforeAll";
      runTimedHooks(s.BeforeAll, s, "beforeAll", hookErr);
      CurrentHookSuite = nullptr;
      CurrentHook.clear();
    }

    // Build the per-test hook chains.
    HookList effectiveBefore = inheritedBeforeEach;
    HookList effectiveAfter;
    if (!s.Skipped) {
      for (const auto &h : s.BeforeEach)
        effectiveBefore.push_back(h);
      for (const auto &h : s.AfterEach)
        effectiveAfter.push_back(h);
    }
    for (const auto &h : inheritedAfterEach)
      effectiveAfter.push_back(h);

    // Tests
    for (const auto &t : s.Tests) {
      if (bailed() || GlobalFailed)
        break;
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed) {
        continue;
      }

      if (t.Todo) {
        for (const auto &r : Reporters)
          r->onTestTodo(t);
        ++Todo;
        continue;
      }

      if (t.Skipped) {
        for (const auto &r : Reporters)
          r->onTestSkip(t);
        ++Skipped;
        continue;
      }

      if (Isolate) {
        runIsolated(s, t, utils::joinTestPath(currentPath(), t.Name));
        continue;
      }

      if (!ensureGlobalSetup())
        break;

      CurrentTest = &t;
      CurrentTestPath = utils::joinTestPath(currentPath(), t.Name);
      if (Worker)
        std::cout << detail::childMarker("begin", CurrentTestPath)
                  << std::flush;
      const auto timeout =
          t.Timeout.count() > 0 ? t.Timeout : SuiteTimeouts.back();
      CurrentTimeout = timeout;
      const int retries = t.Retries >= 0 ? t.Retries : DefaultRetries;

      // Each attempt runs the beforeEach hooks, the test and the afterEach
      // hooks; a failing test is run again up to `retries` times.
      bool ok = true;
      std::string errMsg;
      std::string firstFailure;
      int attempt = 0;
      std::chrono::steady_clock::time_point start;
      for (;;) {
        ++attempt;
        ok = true;
        errMsg.clear();
        start = std::chrono::steady_clock::now();
        CurrentStart = start;
        DeathCounter = 0;
        SnapshotCounter = 0;
        PropertyCall = 0;
        detail::softState().Failures.clear();
        detail::infoState().Unwound.clear();
        if (timeout.count() > 0)
          armWatchdog(start, timeout);

        // Created before the leak window: in a debug MSVC STL, even an
        // empty std::string allocates.
        std::string beforeEachErr;
        std::string afterEachErr;
        const bool checkLeaks = leakCheckFor(t);
        if (checkLeaks)
          detail::beginLeakWindow();

        if (!runHooks(effectiveBefore, s, "beforeEach", beforeEachErr)) {
          ok = false;
          errMsg = beforeEachErr;
        }

        if (ok) {
          try {
            t.Function();
          } catch (const AssertionError &e) {
            ok = false;
            errMsg = failureMessage(e); // Has its context already.
          } catch (const std::exception &e) {
            ok = false;
            errMsg = std::string("threw: ") + e.what() +
                     detail::contextLines(detail::infoState().Unwound);
          } catch (...) {
            ok = false;
            errMsg = "unknown throw" +
                     detail::contextLines(detail::infoState().Unwound);
          }
          detail::infoState().Unwound.clear();
        }

        if (!runHooks(effectiveAfter, s, "afterEach", afterEachErr)) {
          if (ok) {
            ok = false;
            errMsg = afterEachErr;
          }
        }
        // Closed before the failure handling below allocates. A failed
        // test is not checked: its message was allocated in the window.
        const detail::LeakReport leaks =
            checkLeaks ? detail::endLeakWindow() : detail::LeakReport{};
        if (ok && leaks.Count > 0) {
          ok = false;
          errMsg = detail::describeLeaks(leaks);
        }

        // Soft failures fail the test too, listed before a hard failure.
        auto &softFailures = detail::softState().Failures;
        if (!softFailures.empty()) {
          errMsg =
              softFailureMessage(softFailures, ok ? std::string() : errMsg);
          ok = false;
          softFailures.clear();
        }

        // it.failing: a failure is what was expected.
        if (t.ExpectFail) {
          if (ok)
            errMsg = "this test was expected to fail, but it passed; remove "
                     "`.failing`";
          else
            errMsg.clear();
          ok = !ok;
        }

        // The measured time covers the test body and its beforeEach /
        // afterEach hooks, for the last attempt.
        if (timeout.count() > 0)
          disarmWatchdog();
        if (ok || attempt > retries)
          break;
        if (firstFailure.empty())
          firstFailure = errMsg;
      }
      if (!ok && attempt > 1)
        errMsg += "\nfailed " + std::to_string(attempt) + " attempts";

      const auto end = std::chrono::steady_clock::now();
      const auto duration =
          std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);
      CurrentTest = nullptr;

      const std::string testPath = utils::joinTestPath(currentPath(), t.Name);
      RanPaths.insert(testPath);

      if (ok) {
        if (attempt > 1) {
          for (const auto &r : Reporters)
            r->onTestRetried(t, attempt, firstFailure);
        }
        for (const auto &r : Reporters)
          r->onTestPass(t, duration);
        ++Passed;
      } else {
        FailedPaths.push_back(testPath);
        for (const auto &r : Reporters)
          r->onTestFail(t, errMsg, duration);
        ++Failed;
      }
    }

    // Children
    HookList childBefore = inheritedBeforeEach;
    HookList childAfter;
    if (!s.Skipped) {
      for (const auto &h : s.BeforeEach)
        childBefore.push_back(h);
      for (const auto &h : s.AfterEach)
        childAfter.push_back(h);
    }
    for (const auto &h : inheritedAfterEach)
      childAfter.push_back(h);

    for (const auto &c : s.Children) {
      if (bailed() || GlobalFailed)
        break;
      runSuite(c, childDepth, childBefore, childAfter);
    }

    // afterAll
    if (!s.Skipped && !Isolate && !GlobalFailed) {
      std::string afterAllErr;
      CurrentHookSuite = &s;
      CurrentHook = "afterAll";
      runTimedHooks(s.AfterAll, s, "afterAll", afterAllErr);
      CurrentHookSuite = nullptr;
      CurrentHook.clear();
    }

    PathStack.pop_back();
    if (!s.File.empty())
      FileStack.pop_back();
    SuiteTimeouts.pop_back();

    if (isReportable) {
      OpenSuites.pop_back();
      for (const auto &r : Reporters)
        r->onSuiteEnd(s, depth);
    }
  }

  /// CrashHandler callback: see reportCrash.
  static void onCrash(const std::string &crash, void *context) {
    static_cast<Runner *>(context)->reportCrash(crash);
  }

  /// Whether any test or describe sets a timeout, or --timeout was given.
  bool hasTimeouts(const utils::Suite &s) const {
    if (DefaultTimeout.count() > 0 || s.Timeout.count() > 0)
      return true;
    for (const auto &t : s.Tests) {
      if (t.Timeout.count() > 0)
        return true;
    }
    for (const auto &c : s.Children) {
      if (hasTimeouts(c))
        return true;
    }
    return false;
  }

  /// The watchdog thread waits for the deadline of the running test. A C++
  /// thread cannot be stopped from outside, so a test that runs past its
  /// deadline is reported, and the process ends (see reportTimeout).
  void startWatchdog() {
    WatchStop = false;
    WatchArmed = false;
    Watchdog = new std::thread([this]() {
      std::unique_lock<std::mutex> lock(WatchMutex);
      while (!WatchStop) {
        if (!WatchArmed) {
          WatchChanged.wait(lock);
          continue;
        }
        if (WatchChanged.wait_until(lock, WatchDeadline) ==
                std::cv_status::timeout &&
            WatchArmed && std::chrono::steady_clock::now() >= WatchDeadline)
          reportTimeout(); // Ends the process, with the lock held.
      }
    });
  }

  void stopWatchdog() {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchStop = true;
    }
    WatchChanged.notify_all();
    Watchdog->join();
    delete Watchdog;
    Watchdog = nullptr;
  }

  void armWatchdog(std::chrono::steady_clock::time_point start,
                   std::chrono::milliseconds limit) {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchArmed = true;
      WatchDeadline = start + limit;
      WatchLimit = limit;
    }
    WatchChanged.notify_all();
  }

  /// Once this returns, the watchdog can no longer report this test.
  void disarmWatchdog() {
    {
      std::lock_guard<std::mutex> lock(WatchMutex);
      WatchArmed = false;
    }
    WatchChanged.notify_all();
  }

  /// On the watchdog thread, with WatchMutex held: the running test failed
  /// by timing out. The main thread is still inside the test, and only
  /// takes WatchMutex after it, so it cannot report anything meanwhile.
  [[noreturn]] void reportTimeout() {
    const std::string message =
        "timed out after " + std::to_string(WatchLimit.count()) + " ms";
    if (IsolatedChild) {
      std::cout << detail::childMarker("timedout", message) << std::flush;
    } else {
      std::cerr << "\ncest: test \"" << CurrentTestPath << "\" " << message
                << std::endl;
      endRunAbruptly(message, false);
    }
    std::fflush(stdout);
    std::fflush(stderr);
    detail::flushCoverage();
    std::_Exit(ExitCrashed);
  }

  /// Report a crash with what is known: the running test (or hook) fails,
  /// the open suites are closed, and the reporters finish, so a JUnit file
  /// is still written. The process then exits with ExitCrashed.
  void reportCrash(const std::string &crash) {
    if (Worker && CurrentTest == nullptr) {
      // A hook outside a test: the parent gives it to the next test.
      std::cout << detail::childMarker("hook", (CurrentHook.empty()
                                                    ? std::string("beforeAll")
                                                    : CurrentHook) +
                                                   " crashed: " + crash)
                << std::flush;
      return;
    }
    if (IsolatedChild) {
      const std::string where = CurrentTest == nullptr && !CurrentHook.empty()
                                    ? " in " + CurrentHook
                                    : std::string();
      std::cout << detail::childMarker("crashed", crash + where) << std::flush;
      return;
    }

    std::string where = "the run";
    if (CurrentTest != nullptr)
      where = "test \"" + CurrentTestPath + "\"";
    else if (CurrentHookSuite != nullptr)
      where = CurrentHook + " of \"" + currentPath() + "\"";
    std::cerr << "\ncest: " << where << " crashed: " << crash << std::endl;
    endRunAbruptly(crash, true);
  }

  /// The end of reportCrash and reportTimeout: fail the running test with
  /// `message` (as a crash, or as a failure), close the open suites, let
  /// the reporters finish and save the failure cache.
  void endRunAbruptly(const std::string &message, bool crash) {
    if (CurrentTest != nullptr) {
      const auto duration =
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::steady_clock::now() - CurrentStart);
      for (const auto &r : Reporters) {
        if (crash)
          r->onTestCrash(*CurrentTest, message, duration);
        else
          r->onTestFail(*CurrentTest, message, duration);
      }
      ++Failed;
      RanPaths.insert(CurrentTestPath);
      FailedPaths.push_back(CurrentTestPath);
    } else if (CurrentHookSuite != nullptr) {
      for (const auto &r : Reporters)
        r->onHookError(*CurrentHookSuite, CurrentHook, "crashed: " + message);
      ++HookErrorCount;
    }

    for (auto it = OpenSuites.rbegin(); it != OpenSuites.rend(); ++it) {
      for (const auto &r : Reporters)
        r->onSuiteEnd(*it->first, it->second);
    }
    for (const auto &r : Reporters)
      r->onRunEnd(Passed, Failed, Skipped);

    if (UseCache) {
      std::string error;
      const auto next =
          utils::FailureCache::merge(PreviousFailures, RanPaths, FailedPaths);
      utils::FailureCache(CacheDirectory).save(next, error);
    }
    std::cout.flush();
    std::cerr.flush();
  }

  /// --isolate: run one test in a child process and report its result as
  /// if it had run here.
  SnapshotFileState &snapshotFile(const std::string &file) {
    auto found = SnapshotFiles.find(file);
    if (found == SnapshotFiles.end()) {
      found = SnapshotFiles.emplace(file, SnapshotFileState()).first;
      utils::readSnapshotFile(file, found->second.Entries, found->second.Error);
    }
    return found->second;
  }

  /// Record what a snapshot did (here, or in an --isolate / -j child).
  void applySnapshot(const std::string &status, const std::string &file,
                     const utils::SnapshotKey &key, const std::string &value) {
    SnapshotFileState &state = snapshotFile(file);
    state.Used.insert(key);
    if (status == "written" || status == "updated") {
      state.Entries[key] = value;
      state.Dirty = true;
    }
    if (status == "passed")
      ++SnapshotCounts.Passed;
    else if (status == "failed")
      ++SnapshotCounts.Failed;
    else if (status == "written")
      ++SnapshotCounts.Written;
    else if (status == "updated")
      ++SnapshotCounts.Updated;
  }

  void collectAllTests(const utils::Suite &s, const std::string &prefix) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    if (!s.File.empty())
      TestFiles.insert(s.File);
    for (const auto &t : s.Tests)
      AllTestPaths.insert(utils::joinTestPath(path, t.Name));
    for (const auto &c : s.Children)
      collectAllTests(c, path);
  }

  /// At the end of a run: find the obsolete snapshots (of a test that no
  /// longer exists, or that passed without using them), remove them with
  /// -u, write the files that changed, and tell the reporters.
  void finishSnapshots() {
    if (IsolatedChild || DeathChild > 0)
      return;
    for (const auto &source : TestFiles)
      snapshotFile(
          utils::snapshotPathFor(source, SnapshotDirectory).generic_string());
    const std::set<std::string> failed(FailedPaths.begin(), FailedPaths.end());
    for (auto &[file, state] : SnapshotFiles) {
      if (!state.Error.empty())
        continue;
      for (auto it = state.Entries.begin(); it != state.Entries.end();) {
        const utils::SnapshotKey &key = it->first;
        const bool passed =
            RanPaths.count(key.first) > 0 && failed.count(key.first) == 0;
        if (state.Used.count(key) == 0 &&
            (AllTestPaths.count(key.first) == 0 || passed)) {
          if (UpdateSnapshots) {
            it = state.Entries.erase(it);
            state.Dirty = true;
            ++SnapshotCounts.Removed;
            continue;
          }
          ++SnapshotCounts.Obsolete;
          SnapshotCounts.ObsoleteNames.push_back(file + ": " + key.first +
                                                 " (" + key.second + ")");
        }
        ++it;
      }
      std::string error;
      if (state.Dirty && !utils::writeSnapshotFile(file, state.Entries, error))
        std::cerr << "cest: warning: " << error << "\n";
    }
    for (const auto &r : Reporters)
      r->onSnapshots(SnapshotCounts);
  }

  /// --bail: whether enough tests failed to stop the run.
  bool bailed() const { return BailAfter > 0 && Failed >= BailAfter; }

  /// The arguments of an --isolate child or a -j worker.
  std::vector<std::string> childArguments() const {
    std::vector<std::string> args{"--no-random", "--no-cache",
                                  "--cest-property-seed=" +
                                      std::to_string(PropertySeed)};
    if (PropertyCases != 100)
      args.push_back("--property-cases=" + std::to_string(PropertyCases));
    if (DefaultRetries > 0)
      args.push_back("--retries=" + std::to_string(DefaultRetries));
    if (DetectLeaks)
      args.push_back("--detect-leaks");
    if (Benchmarks)
      args.push_back("--benchmark-samples=" + std::to_string(BenchmarkSamples));
    if (UpdateSnapshots)
      args.push_back("--update-snapshots");
    if (SnapshotCi)
      args.push_back("--ci");
    if (!SnapshotDirectory.empty())
      args.push_back("--snapshot-dir=" + SnapshotDirectory);
    if (DefaultTimeout.count() > 0)
      args.push_back("--timeout=" + std::to_string(DefaultTimeout.count()));
    return args;
  }

  /// --isolate: run one test in a child process and report its result as
  /// if it had run here. With -j, wait for the worker that runs it instead.
  void runIsolated(const utils::Suite &s, const utils::TestCase &t,
                   const std::string &path) {
    const auto start = std::chrono::steady_clock::now();
    detail::IsolatedResult result;
    if (Parallel && ScheduledPaths.count(path) > 0) {
      std::unique_lock<std::mutex> lock(WorkerMutex);
      WorkerDone.wait(lock, [&] { return WorkerResults.count(path) > 0; });
      result = WorkerResults[path];
    } else {
      std::vector<std::string> args = childArguments();
      args.insert(args.begin(), "--exact=" + path);
      args.push_back("--cest-isolated-child");
      const utils::ProcessResult child = utils::runProcess(Executable, args);
      result.Started = child.Started;
      result.Crashed = child.Crashed;
      result.Crash = child.Crash;
      result.ExitCode = child.ExitCode;
      result.Report = detail::parseChildOutput(child.Output);
    }
    const auto duration =
        result.Report.DurationNs >= 0
            ? std::chrono::nanoseconds(result.Report.DurationNs)
            : std::chrono::duration_cast<std::chrono::nanoseconds>(
                  std::chrono::steady_clock::now() - start);
    const detail::ChildReport &report = result.Report;

    RanPaths.insert(path);
    const auto fail = [&](const std::string &message, bool crashed) {
      FailedPaths.push_back(path);
      for (const auto &r : Reporters) {
        if (crashed)
          r->onTestCrash(t, message, duration);
        else
          r->onTestFail(t, message, duration);
      }
      ++Failed;
    };

    for (const auto &[hook, message] : report.HookErrors) {
      for (const auto &r : Reporters)
        r->onHookError(s, hook, message);
      ++HookErrorCount;
    }

    for (const auto &line : report.Benchmarks) {
      utils::BenchmarkResult benchmark;
      if (utils::decodeBenchmark(line, benchmark))
        reportBenchmark(benchmark);
    }

    for (const auto &line : report.HookTimes) {
      reporters::HookTiming timing;
      if (detail::decodeHookTiming(line, timing))
        reportHookTiming(timing);
    }

    for (const auto &line : report.Snapshots) {
      std::vector<std::string> fields;
      std::size_t at = 0;
      for (int i = 0; i < 4; ++i) {
        const std::size_t end = line.find('\x1f', at);
        if (end == std::string::npos)
          break;
        fields.push_back(line.substr(at, end - at));
        at = end + 1;
      }
      if (fields.size() == 4)
        applySnapshot(fields[0], fields[1], {fields[2], fields[3]},
                      line.substr(at));
    }

    const std::string output = detail::childOutputSuffix(report.Output);
    if (!result.Started) {
      fail("could not run '" + Executable + "'", false);
    } else if (report.Status == "crashed") {
      fail(report.Message + output, true);
    } else if (result.Crashed) {
      fail(result.Crash + output, true);
    } else if (report.Status == "failed" || report.Status == "timedout") {
      fail(report.Message + output, false);
    } else if (report.Status == "passed") {
      if (report.Attempts > 1) {
        for (const auto &r : Reporters)
          r->onTestRetried(t, report.Attempts, report.FirstFailure);
      }
      for (const auto &r : Reporters)
        r->onTestPass(t, duration);
      ++Passed;
    } else if (report.Status == "skipped") {
      RanPaths.erase(path);
      for (const auto &r : Reporters)
        r->onTestSkip(t);
      ++Skipped;
    } else {
      fail("the isolated test reported no result (exit code " +
               std::to_string(result.ExitCode) + ")" + output,
           false);
    }
  }

  /// The paths of the tests runSuite will run (not report as skipped), in
  /// its order: what the -j workers are given.
  void collectRunPaths(const utils::Suite &s, const std::string &prefix,
                       std::vector<std::string> &out) const {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant)
      return;
    const std::string path = utils::joinTestPath(prefix, s.Name);
    for (const auto &t : s.Tests) {
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed)
        continue;
      if (!t.Skipped && !t.Todo)
        out.push_back(utils::joinTestPath(path, t.Name));
    }
    for (const auto &c : s.Children)
      collectRunPaths(c, path, out);
  }

  /// -j: cut the tests into chunks (about four per worker, so that a
  /// slow chunk does not hold the others back) and start the workers.
  void startWorkers() {
    std::vector<std::string> all;
    collectRunPaths(Root, "", all);
    std::vector<std::string> paths;
    ScheduledPaths.clear();
    for (const auto &path : all) {
      if (ScheduledPaths.insert(path).second)
        paths.push_back(path);
    }
    WorkerResults.clear();
    WorkQueue.clear();
    const std::size_t jobs = static_cast<std::size_t>(Jobs);
    const std::size_t size =
        std::max<std::size_t>(1, (paths.size() + jobs * 4 - 1) / (jobs * 4));
    for (std::size_t i = 0; i < paths.size(); i += size)
      WorkQueue.emplace_back(
          paths.begin() + static_cast<std::ptrdiff_t>(i),
          paths.begin() +
              static_cast<std::ptrdiff_t>(std::min(i + size, paths.size())));
    const std::size_t threads = std::min(jobs, WorkQueue.size());
    for (std::size_t i = 0; i < threads; ++i)
      WorkerThreads.emplace_back([this]() { workerLoop(); });
  }

  void joinWorkers() {
    for (auto &thread : WorkerThreads)
      thread.join();
    WorkerThreads.clear();
  }

  void workerLoop() {
    for (;;) {
      std::vector<std::string> chunk;
      {
        std::lock_guard<std::mutex> lock(WorkerMutex);
        if (WorkQueue.empty())
          return;
        chunk = std::move(WorkQueue.front());
        WorkQueue.pop_front();
      }
      runChunk(std::move(chunk));
    }
  }

  void storeResult(const std::string &path, detail::IsolatedResult result) {
    {
      std::lock_guard<std::mutex> lock(WorkerMutex);
      WorkerResults.emplace(path, std::move(result));
    }
    WorkerDone.notify_all();
  }

  /// Run `paths` in worker processes until each has a result. A worker
  /// that crashes or times out fails that test only: the tests it did not
  /// reach go to a new worker.
  void runChunk(std::vector<std::string> paths) {
    std::vector<std::string> args = childArguments();
    args.push_back("--cest-worker");
    while (!paths.empty()) {
      std::string input;
      for (const auto &path : paths)
        input += path + "\n";
      const utils::ProcessResult child =
          utils::runProcess(Executable, args, input);
      if (!child.Started) {
        for (const auto &path : paths) {
          detail::IsolatedResult result;
          result.Started = false;
          storeResult(path, result);
        }
        return;
      }

      const detail::WorkerOutput output =
          detail::splitWorkerOutput(child.Output);
      const bool died = child.Crashed || child.ExitCode == ExitCrashed;
      bool diedInTest = false;
      for (std::size_t i = 0; i < output.Tests.size(); ++i) {
        const auto &[path, text] = output.Tests[i];
        detail::IsolatedResult result;
        result.Report = detail::parseChildOutput(text);
        result.ExitCode = child.ExitCode;
        const bool last = i + 1 == output.Tests.size();
        if (last && died &&
            (result.Report.Status.empty() ||
             result.Report.Status == "crashed" ||
             result.Report.Status == "timedout")) {
          diedInTest = true;
          result.Crashed = result.Report.Status.empty();
          result.Crash = child.Crashed ? child.Crash
                                       : "the worker process ended with "
                                         "code " +
                                             std::to_string(child.ExitCode);
        }
        paths.erase(std::remove(paths.begin(), paths.end(), path), paths.end());
        storeResult(path, std::move(result));
      }

      if (!died) {
        // It ended normally: what it did not report, it did not run.
        for (const auto &path : paths) {
          detail::IsolatedResult result;
          result.ExitCode = child.ExitCode;
          result.Report = detail::parseChildOutput(output.Trailing);
          result.Report.Status.clear();
          storeResult(path, std::move(result));
        }
        return;
      }
      if (!diedInTest && !paths.empty()) {
        // It died between tests (a beforeAll): the next test fails, with
        // the hook's error, so that every round makes progress.
        detail::IsolatedResult result;
        result.Report = detail::parseChildOutput(output.Trailing);
        result.Crashed = true;
        result.Crash = "the worker process crashed before the test began" +
                       (child.Crashed ? ": " + child.Crash : std::string());
        storeResult(paths.front(), std::move(result));
        paths.erase(paths.begin());
      }
    }
  }

  /// Remove the tests the filter, setExactTest and --failed-first-only
  /// exclude. `filtering` is set when any of them applies.
  void narrowTree(const std::set<std::string> &failedBefore, bool &filtering,
                  int &excluded) {
    resolveTags(Root, {});

    if (!FilterPattern.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return matchesFilter(path);
      });
    }

    if (!ExcludePattern.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return ExcludeIsRegex ? !std::regex_search(path, ExcludeRegex)
                              : path.find(ExcludePattern) == std::string::npos;
      });
    }

    if (!IncludedTags.empty() || !ExcludedTags.empty()) {
      filtering = true;
      excluded += applyTestFilter(
          Root, "", [this](const std::string &, const utils::TestCase &t) {
            const auto has = [&t](const std::vector<std::string> &tags) {
              for (const auto &tag : tags)
                if (std::find(t.Tags.begin(), t.Tags.end(), tag) !=
                    t.Tags.end())
                  return true;
              return false;
            };
            // --exclude-tag wins over --tag.
            return !has(ExcludedTags) &&
                   (IncludedTags.empty() || has(IncludedTags));
          });
    }

    if (!WorkerPaths.empty()) {
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return WorkerPaths.count(path) > 0;
      });
    }

    if (!ExactPath.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return path == ExactPath;
      });
    }

    // With nothing in the cache, --failed-first-only has nothing to narrow
    // down to, so it runs everything (like pytest's --last-failed).
    if (FailedOnly && !failedBefore.empty()) {
      filtering = true;
      excluded += applyFilter(Root, "", [&failedBefore](const std::string &p) {
        return failedBefore.count(p) > 0;
      });
    }

    EmptyShard = false;
    if (ShardTotal > 0) {
      filtering = true;
      const bool hadTests = !Root.Tests.empty() || !Root.Children.empty();
      excluded += applyFilter(Root, "", [this](const std::string &path) {
        return shardOf(path, ShardTotal) == ShardIndex;
      });
      EmptyShard = hadTests && Root.Tests.empty() && Root.Children.empty();
    }
  }

  /// The tests runSuite would report, with the same focus rules.
  void collectTests(const utils::Suite &s, const std::string &prefix,
                    const std::string &file,
                    std::vector<ListedTest> &out) const {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant)
      return;
    const std::string path = utils::joinTestPath(prefix, s.Name);
    const std::string &suiteFile = s.File.empty() ? file : s.File;
    for (const auto &t : s.Tests) {
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed)
        continue;
      out.push_back({utils::joinTestPath(path, t.Name), suiteFile, t.Skipped,
                     HasFocus, t.Todo, t.ExpectFail, t.Tags});
    }
    for (const auto &c : s.Children)
      collectTests(c, path, suiteFile, out);
  }

  /// Give each test the tags of its describes, after its own, once each.
  static void resolveTags(utils::Suite &s,
                          const std::vector<std::string> &inherited) {
    std::vector<std::string> tags = inherited;
    const auto merge = [](std::vector<std::string> &into,
                          const std::vector<std::string> &from) {
      for (const auto &tag : from)
        if (std::find(into.begin(), into.end(), tag) == into.end())
          into.push_back(tag);
    };
    merge(tags, s.Tags);
    for (auto &t : s.Tests)
      merge(t.Tags, tags);
    for (auto &c : s.Children)
      resolveTags(c, tags);
  }

  bool matchesFilter(const std::string &path) const {
    if (FilterIsRegex)
      return std::regex_search(path, FilterRegex);
    return path.find(FilterPattern) != std::string::npos;
  }

  /// Remove every test whose full path `keep` rejects, and the suites left
  /// empty by that. Returns the number of tests removed. Runs before dryRun
  /// so that focus (`.only`) is resolved among the surviving tests only.
  int applyFilter(utils::Suite &s, const std::string &prefix,
                  const std::function<bool(const std::string &)> &keep) {
    return applyTestFilter(
        s, prefix, [&keep](const std::string &path, const utils::TestCase &) {
          return keep(path);
        });
  }

  /// applyFilter with the test too, for its tags.
  int applyTestFilter(
      utils::Suite &s, const std::string &prefix,
      const std::function<bool(const std::string &, const utils::TestCase &)>
          &keep) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    int excluded = 0;

    std::vector<utils::TestCase> keptTests;
    for (auto &t : s.Tests) {
      if (keep(utils::joinTestPath(path, t.Name), t))
        keptTests.push_back(std::move(t));
      else
        ++excluded;
    }
    s.Tests = std::move(keptTests);

    std::vector<utils::Suite> keptChildren;
    for (auto &c : s.Children) {
      excluded += applyTestFilter(c, path, keep);
      if (!c.Tests.empty() || !c.Children.empty())
        keptChildren.push_back(std::move(c));
    }
    s.Children = std::move(keptChildren);

    return excluded;
  }

  static bool containsFailure(const utils::Suite &s, const std::string &prefix,
                              const std::set<std::string> &failed) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    for (const auto &t : s.Tests) {
      if (failed.count(utils::joinTestPath(path, t.Name)) > 0)
        return true;
    }
    for (const auto &c : s.Children) {
      if (containsFailure(c, path, failed))
        return true;
    }
    return false;
  }

  /// Reorder the tree in place: tests (and describe blocks holding tests)
  /// that failed last time come first, in registration order; everything else
  /// is shuffled when `shuffler` is given. Hooks of the same kind within a
  /// suite are shuffled too. Does nothing to a suite's own hooks without a
  /// shuffler.
  void orderTree(utils::Suite &s, const std::string &prefix,
                 const std::set<std::string> &failed,
                 utils::Shuffler *shuffler) {
    const std::string path = utils::joinTestPath(prefix, s.Name);

    if (shuffler != nullptr) {
      shuffler->shuffle(s.BeforeAll);
      shuffler->shuffle(s.AfterAll);
      shuffler->shuffle(s.BeforeEach);
      shuffler->shuffle(s.AfterEach);
    }

    utils::orderItems(
        s.Tests,
        [&](const utils::TestCase &t) {
          return failed.count(utils::joinTestPath(path, t.Name)) > 0;
        },
        shuffler);
    utils::orderItems(
        s.Children,
        [&](const utils::Suite &c) { return containsFailure(c, path, failed); },
        shuffler);

    for (auto &c : s.Children)
      orderTree(c, path, failed, shuffler);
  }

  std::string currentPath() const {
    std::string path;
    for (const auto &name : PathStack)
      path = utils::joinTestPath(path, name);
    return path;
  }

  void dryRun(utils::Suite &s) {
    if (s.Focussed) {
      HasFocus = true;
    }

    for (auto &child : s.Children) {
      dryRun(child);

      if (child.Focussed || child.HasFocussedDescendant) {
        s.HasFocussedDescendant = true;
      }
    }

    for (auto &test : s.Tests) {
      if (test.Focussed) {
        HasFocus = true;
        s.HasFocussedDescendant = true;
      }
    }
  }
};

namespace detail {

inline std::chrono::milliseconds asyncWaitLimit() {
  const auto timeout = Runner::instance().currentTimeout();
  return timeout.count() > 0 ? timeout : DefaultAsyncWait;
}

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

inline std::optional<std::string> matchSnapshot(const std::string &value,
                                                const std::string &name,
                                                const SourceLocation &where) {
  return Runner::instance().matchSnapshot(value, name, where);
}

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