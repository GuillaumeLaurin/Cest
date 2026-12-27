#ifndef CEST_MOCKS_SPY_HPP
#define CEST_MOCKS_SPY_HPP

/**
 * @file cest/mocks/spy.hpp
 * @brief cest::spy(): a MockFn that records the calls of an existing
 * callable and forwards them to it.
 */

#include "cest/mocks/mock.hpp"

#include <functional>
#include <type_traits>
#include <utility>

namespace cest {

namespace detail {

/// @brief The `R(Args...)` signature of a callable, as `type`: function
/// pointers and references, std::function, and lambdas / functors with a
/// single non-template, non-overloaded operator().
template <typename T, typename = void> struct callable_signature;

/// @cond CEST_SPECIALIZATIONS

template <typename R, typename... Args>
struct callable_signature<R (*)(Args...)> {
  using type = R(Args...);
};

template <typename R, typename... Args> struct callable_signature<R(Args...)> {
  using type = R(Args...);
};

template <typename F>
struct callable_signature<F, std::void_t<decltype(&F::operator())>>
    : callable_signature<decltype(&F::operator())> {};

template <typename C, typename R, typename... Args>
struct callable_signature<R (C::*)(Args...) const> {
  using type = R(Args...);
};

template <typename C, typename R, typename... Args>
struct callable_signature<R (C::*)(Args...)> {
  using type = R(Args...);
};

template <typename R, typename... Args>
struct callable_signature<R (*)(Args...) noexcept> {
  using type = R(Args...);
};

template <typename C, typename R, typename... Args>
struct callable_signature<R (C::*)(Args...) const noexcept> {
  using type = R(Args...);
};

/// @endcond

} // namespace detail

/**
 * @brief Wraps an existing callable in a MockFn that records every call and
 *        forwards it to the original (like Jest's `jest.spyOn`).
 *
 * Works on lambdas, std::function and plain function pointers. The result is a
 * regular MockFn, so `callCount()`, `calls()`, `mockClear()`,
 * `expect(...).toHaveBeenCalledWith(...)` and `CallOrder` all work. Calling
 * `mockImplementation` replaces the forwarding; `mockReset` removes it.
 *
 * @code
 * auto real = [](int a, int b) { return a + b; };
 * auto spied = spy(real);
 * spied(1, 2);                                // returns 3, and is recorded
 * expect(spied).toHaveBeenCalledWith(1, 2);
 * @endcode
 *
 * The callable receives the arguments of the caller, so it can change one it
 * takes by reference. The recorded calls are copies, made before it runs.
 *
 * @param callable The callable to spy on.
 * @return A MockFn with the callable's signature that forwards to it.
 */
template <typename F> auto spy(F &&callable) {
  using Fn = std::remove_cv_t<std::remove_reference_t<F>>;
  using Sig = typename detail::callable_signature<Fn>::type;
  MockFn<Sig> mock;
  mock.mockImplementation(
      typename MockFn<Sig>::ImplType(std::forward<F>(callable)));
  return mock;
}

/// @brief Same as spy(callable), for a CallOrder-tracked spy.
/// @param order Records the order of this spy's calls.
/// @param callable The callable to spy on.
/// @return A MockFn with the callable's signature that forwards to it.
template <typename F> auto spy(CallOrder &order, F &&callable) {
  using Fn = std::remove_cv_t<std::remove_reference_t<F>>;
  using Sig = typename detail::callable_signature<Fn>::type;
  MockFn<Sig> mock(order);
  mock.mockImplementation(
      typename MockFn<Sig>::ImplType(std::forward<F>(callable)));
  return mock;
}

} // namespace cest

#endif // CEST_MOCKS_SPY_HPP
