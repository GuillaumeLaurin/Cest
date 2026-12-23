#ifndef CEST_TYPE_TRAITS_HPP
#define CEST_TYPE_TRAITS_HPP

#include <concepts>
#include <ostream>
#include <type_traits>

/**
 * @file cest/type_traits.hpp
 * @brief Traits that decide how a value is printed and which matchers apply.
 */

namespace cest {

/**
 * @brief Whether `std::ostream << const T&` compiles.
 * @tparam T The type to test.
 */
template <typename T, typename = void>
struct is_streamable : std::false_type {};

template <typename T>
struct is_streamable<T, std::void_t<decltype(std::declval<std::ostream &>()
                                             << std::declval<const T &>())>>
    : std::true_type {};

/**
 * @brief Whether `T` looks like a standard container: it has `value_type`,
 * `iterator`, `begin()`, `end()` and `size()`.
 * @tparam T The type to test.
 */
template <typename T, typename = void> struct is_container : std::false_type {};

template <typename T>
struct is_container<T, std::void_t<typename T::value_type, typename T::iterator,
                                   decltype(std::declval<T>().begin()),
                                   decltype(std::declval<T>().end()),
                                   decltype(std::declval<T>().size())>>
    : std::true_type {};

/// @brief `is_container<T>::value`.
template <typename T>
inline constexpr bool is_container_v = is_container<T>::value;

/**
 * @brief Customization point: specialize it as `std::true_type` to declare
 * that `T` supports the matcher named by `MatcherTag`.
 * @tparam T The type of the value under test.
 * @tparam MatcherTag A tag type that names the matcher.
 */
template <typename T, typename MatcherTag>
struct has_matcher : std::false_type {};

/// @brief Satisfied when has_matcher<T, MatcherTag> is true.
template <typename T, typename MatcherTag>
concept HasMatcher = has_matcher<T, MatcherTag>::value;

} // namespace cest

#endif // CEST_TYPE_TRAITS_HPP