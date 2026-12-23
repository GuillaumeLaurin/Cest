#ifndef CEST_FIXTURE_HPP
#define CEST_FIXTURE_HPP

/**
 * @file cest/fixture.hpp
 * @brief cest::fixture(): a value created fresh for every test, without
 * inheritance.
 */

#include "cest/core.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

namespace cest {

/**
 * @brief A value created fresh before every test of the enclosing describe and
 *        destroyed after it.
 *
 * Obtained from fixture(). A Fixture is a cheap handle onto shared state, so
 * it can be copied into the lambdas passed to it(); capture it *by value*
 * (`[db]` or `[=]`) because the describe body has returned by the time the
 * tests run, which makes a by-reference capture dangle.
 */
template <typename T> class Fixture {
public:
  /// @brief Creates the instance of a test.
  using Factory = std::function<T()>;
  /// @brief Cleans an instance up after its test.
  using Teardown = std::function<void(T &)>;

  /// @brief The current test's instance.
  /// @return A reference to it.
  /// @throws std::logic_error When used outside a test.
  T &get() const {
    if (!State->Slot)
      throw std::logic_error("cest: fixture used outside of a test (it is only "
                             "alive between beforeEach and afterEach)");
    return State->Slot->Value;
  }

  /// @brief Member access on the current test's instance.
  /// @return A pointer to it.
  T *operator->() const { return &get(); }
  /// @brief The current test's instance.
  /// @return A reference to it.
  T &operator*() const { return get(); }

  /// @brief Whether get() may be called.
  /// @return True while a test is running.
  bool alive() const { return State->Slot.has_value(); }

  /// @brief Implementation detail, shared by the fixture() hooks and every
  /// copy: holds the instance, built in place by the factory.
  struct Holder {
    /// @brief Builds the instance.
    /// @param factory The fixture's factory.
    template <typename F> explicit Holder(F &factory) : Value(factory()) {}
    T Value; ///< The instance.
  };
  /// @brief Implementation detail: the current test's instance, if any.
  struct SharedState {
    std::optional<Holder> Slot; ///< Empty between tests.
  };

  /// @brief A handle onto the shared state. Use fixture() instead.
  /// @param state The state shared with the hooks.
  explicit Fixture(std::shared_ptr<SharedState> state)
      : State(std::move(state)) {}

private:
  std::shared_ptr<SharedState> State;
};

/**
 * @brief Registers a beforeEach/afterEach pair managing one T per test.
 *
 * @param factory   Called before each test; its result is the test's instance.
 * @param teardown  Optional; called with the instance after each test, before
 *                  it is destroyed. It runs even when the test failed.
 *
 * Must be called in a describe() body or at the top of a TEST_SUITE, like the
 * hooks it wraps.
 *
 * @return A handle to the current test's instance, to capture by value.
 */
template <typename T>
Fixture<T> fixture(typename Fixture<T>::Factory factory,
                   typename Fixture<T>::Teardown teardown = nullptr) {
  auto state = std::make_shared<typename Fixture<T>::SharedState>();

  beforeEach([state, factory = std::move(factory)]() mutable {
    state->Slot.reset();
    state->Slot.emplace(factory);
  });

  afterEach([state, teardown = std::move(teardown)]() {
    if (!state->Slot)
      return;
    try {
      if (teardown)
        teardown(state->Slot->Value);
    } catch (...) {
      state->Slot.reset(); // always destroy the instance, then report
      throw;
    }
    state->Slot.reset();
  });

  return Fixture<T>(std::move(state));
}

} // namespace cest

#endif // CEST_FIXTURE_HPP
