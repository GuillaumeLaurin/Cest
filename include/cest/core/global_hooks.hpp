#ifndef CEST_CORE_GLOBAL_HOOKS_HPP
#define CEST_CORE_GLOBAL_HOOKS_HPP

/**
 * @file cest/core/global_hooks.hpp
 * @brief What runs once per test binary: the registry behind
 * CEST_GLOBAL_SETUP, CEST_GLOBAL_TEARDOWN and CEST_GLOBAL_FIXTURE, and
 * cest::GlobalFixture.
 */

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace cest {

namespace detail {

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

} // namespace cest

#endif // CEST_CORE_GLOBAL_HOOKS_HPP
