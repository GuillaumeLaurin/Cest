#ifndef CEST_UTILS_ORDERING_HPP
#define CEST_UTILS_ORDERING_HPP

/**
 * @file cest/utils/ordering.hpp
 * @brief Seeds and a shuffle that give the same order on every platform.
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <random>
#include <utility>
#include <vector>

namespace cest {

namespace utils {

/**
 * @brief A fresh seed for a randomized run.
 * @return A number below one billion: small enough to read out loud and to
 * type on a command line (`--seed=123456789`).
 */
inline std::uint64_t makeRandomSeed() {
  std::random_device device;
  return static_cast<std::uint64_t>(device()) % 1000000000ULL;
}

/**
 * @brief Deterministic shuffling, identical on every platform.
 *
 * std::shuffle and std::uniform_int_distribution are allowed to differ
 * between standard libraries, which would make a seed printed by a CI run on
 * Linux useless on a Windows laptop. This uses a Fisher-Yates shuffle driven
 * directly by std::mt19937_64, whose output sequence the standard fixes.
 * (The `% n` introduces a bias far below anything that matters for ordering
 * tests.)
 */
class Shuffler {
public:
  /// @brief Creates a shuffler whose order depends on `seed` only.
  /// @param seed The seed of the generator.
  explicit Shuffler(std::uint64_t seed) : Rng(seed) {}

  /**
   * @brief Shuffles [first, last) in place.
   * @tparam Iterator A random-access iterator.
   * @param first The first item.
   * @param last One past the last item.
   */
  template <typename Iterator> void shuffle(Iterator first, Iterator last) {
    auto count = static_cast<std::size_t>(std::distance(first, last));
    for (std::size_t i = count; i > 1; --i) {
      const std::size_t j = static_cast<std::size_t>(Rng() % i);
      std::swap(*(first + static_cast<std::ptrdiff_t>(i - 1)),
                *(first + static_cast<std::ptrdiff_t>(j)));
    }
  }

  /// @brief Shuffles a whole vector in place.
  /// @param items The items to shuffle.
  template <typename T> void shuffle(std::vector<T> &items) {
    shuffle(items.begin(), items.end());
  }

private:
  std::mt19937_64 Rng;
};

/**
 * @brief Put the items for which `isPriority` is true first, in their
 *        original order, and shuffle the remaining ones when a shuffler is
 *        given.
 *
 * This is how `--failed-first` and `--seed` combine: previously failed items
 * stay deterministic, everything else is shuffled.
 *
 * @param items The items to order, in place.
 * @param isPriority Called with each item: true puts it first.
 * @param shuffler Shuffles the other items, or nullptr to keep their order.
 */
template <typename T, typename Predicate>
void orderItems(std::vector<T> &items, Predicate isPriority,
                Shuffler *shuffler) {
  auto restBegin =
      std::stable_partition(items.begin(), items.end(),
                            [&](const T &item) { return isPriority(item); });
  if (shuffler != nullptr)
    shuffler->shuffle(restBegin, items.end());
}

} // namespace utils

} // namespace cest

#endif // CEST_UTILS_ORDERING_HPP
