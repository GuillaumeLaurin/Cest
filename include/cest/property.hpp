#ifndef CEST_PROPERTY_HPP
#define CEST_PROPERTY_HPP

/**
 * @file include/cest/property.hpp
 *
 * Property-based testing: cest::forAll runs a check on many generated
 * inputs and, on a failure, shrinks the input to a minimal counterexample.
 *
 * Shrinking is integrated: a generator returns a Shrinkable, a value with
 * the (lazily computed) simpler values it can shrink to. map, filter,
 * oneOf, tuple and build shrink through it, with no shrinker to write.
 *
 * Included by core.hpp, after the Runner.
 */
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace cest {

namespace gen {

/// The random source of one generated case.
class Random {
public:
  explicit Random(std::uint64_t seed) : Engine(seed) {}

  /// Uniform in [low, high].
  template <typename I> I integer(I low, I high) {
    if constexpr (sizeof(I) < sizeof(short)) {
      std::uniform_int_distribution<int> d(low, high);
      return static_cast<I>(d(Engine));
    } else {
      std::uniform_int_distribution<I> d(low, high);
      return d(Engine);
    }
  }

  /// Uniform in [low, high).
  template <typename F> F real(F low, F high) {
    std::uniform_real_distribution<F> d(low, high);
    return d(Engine);
  }

  bool chance(double probability) {
    return std::uniform_real_distribution<double>(0, 1)(Engine) < probability;
  }

  std::size_t index(std::size_t count) {
    return integer<std::size_t>(0, count - 1);
  }

private:
  std::mt19937_64 Engine;
};

/// A value and the simpler values it shrinks to, simplest first.
template <typename T> class Shrinkable {
public:
  using Children = std::function<std::vector<Shrinkable>()>;

  explicit Shrinkable(T value, Children children = nullptr)
      : Value(std::make_shared<const T>(std::move(value))),
        Shrink(std::move(children)) {}

  const T &value() const { return *Value; }

  std::vector<Shrinkable> shrinks() const {
    return Shrink ? Shrink() : std::vector<Shrinkable>();
  }

  /// The same tree, with `f` applied to every value.
  template <typename F>
  auto map(F f) const
      -> Shrinkable<std::decay_t<std::invoke_result_t<F &, const T &>>> {
    using U = std::decay_t<std::invoke_result_t<F &, const T &>>;
    const Shrinkable self = *this;
    return Shrinkable<U>(f(value()), [self, f]() {
      std::vector<Shrinkable<U>> out;
      for (const auto &child : self.shrinks())
        out.push_back(child.map(f));
      return out;
    });
  }

  /// The same tree, without the values that fail `pred`. A rejected
  /// value is skipped, not cut: the values it shrinks to take its place
  /// (up to FilterSkipDepth rejected values in a row), so shrinking does
  /// not stop just because the next simpler value is filtered out.
  template <typename P> Shrinkable filter(P pred) const {
    const Shrinkable self = *this;
    return Shrinkable(value(), [self, pred]() {
      std::vector<Shrinkable> out;
      collectFiltered(self, pred, 0, out);
      return out;
    });
  }

  /// How many rejected values in a row filter() looks past.
  static constexpr int FilterSkipDepth = 3;

private:
  template <typename P>
  static void collectFiltered(const Shrinkable &node, const P &pred,
                              int skipped, std::vector<Shrinkable> &out) {
    for (const auto &child : node.shrinks()) {
      if (pred(child.value()))
        out.push_back(child.filter(pred));
      else if (skipped < FilterSkipDepth)
        collectFiltered(child, pred, skipped + 1, out);
    }
  }

  std::shared_ptr<const T> Value;
  Children Shrink;
};

/**
 * @brief A generator of T: given a random source and a size (0 for the
 *        first case, growing with the case number), a Shrinkable<T>.
 */
template <typename T> class Gen {
public:
  using ValueType = T;
  using Function = std::function<Shrinkable<T>(Random &, std::size_t)>;

  explicit Gen(Function function) : F(std::move(function)) {}

  Shrinkable<T> operator()(Random &random, std::size_t size) const {
    return F(random, size);
  }

  /// A generator of f(x), shrinking as x does.
  template <typename M> auto map(M f) const {
    using U = std::decay_t<std::invoke_result_t<M &, const T &>>;
    const Gen self = *this;
    return Gen<U>([self, f](Random &random, std::size_t size) {
      return self(random, size).map(f);
    });
  }

  /// Only the values that satisfy `pred`; up to 100 tries per value.
  template <typename P> Gen filter(P pred) const {
    const Gen self = *this;
    return Gen([self, pred](Random &random, std::size_t size) {
      for (int attempt = 0; attempt < 100; ++attempt) {
        auto candidate = self(random, size + static_cast<std::size_t>(attempt));
        if (pred(candidate.value()))
          return candidate.filter(pred);
      }
      throw std::runtime_error(
          "cest::gen::filter: no generated value passed the filter in 100 "
          "tries; generate the values directly instead");
    });
  }

private:
  Function F;
};

namespace detail {

/// x shrinks to `target`, then halfway there, a quarter of the way, ...
/// `target` is between 0 and x, so x - target does not overflow.
template <typename I> Shrinkable<I> integralTree(I x, I target) {
  return Shrinkable<I>(x, [x, target]() {
    std::vector<Shrinkable<I>> out;
    if (x == target)
      return out;
    out.push_back(integralTree(target, target));
    const I distance = static_cast<I>(x - target);
    for (I step = static_cast<I>(distance / 2); step != 0;
         step = static_cast<I>(step / 2))
      out.push_back(integralTree(static_cast<I>(x - step), target));
    return out;
  });
}

/// The value of [low, high] closest to 0.
template <typename I> I closestToZero(I low, I high) {
  if (low <= I(0) && I(0) <= high)
    return I(0);
  return low > I(0) ? low : high;
}

/// x shrinks to 0, to its integral part, to -x when negative, then
/// toward 0 by halving the distance (x - x/2, x - x/4, ...) while
/// |x| >= 1. NaN and infinities shrink to 0.
template <typename F> Shrinkable<F> floatTree(F x) {
  return Shrinkable<F>(x, [x]() {
    std::vector<Shrinkable<F>> out;
    if (std::isnan(x) || std::isinf(x)) {
      out.push_back(floatTree(F(0)));
      return out;
    }
    if (x < F(0) || x > F(0))
      out.push_back(floatTree(F(0)));
    const F whole = std::trunc(x);
    if (whole < x || whole > x)
      out.push_back(floatTree(whole));
    if (x < F(0))
      out.push_back(floatTree(-x));
    if (std::abs(x) >= F(1)) {
      F step = x / 2;
      for (int k = 0; k < 16 && std::abs(step) >= F(0.5); ++k, step /= 2)
        out.push_back(floatTree(x - step));
    }
    return out;
  });
}

template <typename C, typename E>
C buildContainer(const std::vector<Shrinkable<E>> &elements) {
  C out;
  for (const auto &e : elements)
    out.insert(out.end(), e.value());
  return out;
}

/// Shrinks by removing chunks (all, halves, quarters, ... single
/// elements), then by shrinking one element.
template <typename C, typename E>
Shrinkable<C> containerTree(std::vector<Shrinkable<E>> elements) {
  C value = buildContainer<C>(elements);
  return Shrinkable<C>(std::move(value), [elements]() {
    std::vector<Shrinkable<C>> out;
    const std::size_t n = elements.size();
    for (std::size_t chunk = n; chunk > 0; chunk /= 2) {
      for (std::size_t start = 0; start + chunk <= n; start += chunk) {
        std::vector<Shrinkable<E>> rest;
        rest.reserve(n - chunk);
        rest.insert(rest.end(), elements.begin(),
                    elements.begin() + static_cast<std::ptrdiff_t>(start));
        rest.insert(rest.end(),
                    elements.begin() +
                        static_cast<std::ptrdiff_t>(start + chunk),
                    elements.end());
        out.push_back(containerTree<C>(std::move(rest)));
      }
    }
    for (std::size_t i = 0; i < n; ++i) {
      for (const auto &child : elements[i].shrinks()) {
        auto copy = elements;
        copy[i] = child;
        out.push_back(containerTree<C>(std::move(copy)));
      }
    }
    return out;
  });
}

template <typename... T, std::size_t... I>
Shrinkable<std::tuple<T...>>
tupleTree(const std::tuple<Shrinkable<T>...> &parts,
          std::index_sequence<I...>) {
  std::tuple<T...> value(std::get<I>(parts).value()...);
  return Shrinkable<std::tuple<T...>>(std::move(value), [parts]() {
    std::vector<Shrinkable<std::tuple<T...>>> out;
    // Shrink one component at a time, the first ones first.
    (
        [&] {
          for (const auto &child : std::get<I>(parts).shrinks()) {
            auto copy = parts;
            std::get<I>(copy) = child;
            out.push_back(tupleTree(copy, std::index_sequence<I...>{}));
          }
        }(),
        ...);
    return out;
  });
}

} // namespace detail

/// Always `value`; it does not shrink.
template <typename T> Gen<T> just(T value) {
  return Gen<T>(
      [value](Random &, std::size_t) { return Shrinkable<T>(value); });
}

/// Integers in [low, high], shrinking toward the one closest to 0.
template <typename I> Gen<I> inRange(I low, I high) {
  static_assert(std::is_integral_v<I>, "gen::inRange takes integers");
  if (high < low)
    throw std::invalid_argument("cest::gen::inRange: low > high");
  return Gen<I>([low, high](Random &random, std::size_t) {
    return detail::integralTree(random.integer(low, high),
                                detail::closestToZero(low, high));
  });
}

/// Floating-point values in [low, high), shrinking toward simple values
/// inside the range.
template <typename F> Gen<F> realInRange(F low, F high) {
  static_assert(std::is_floating_point_v<F>, "gen::realInRange takes floats");
  if (!(low < high))
    throw std::invalid_argument("cest::gen::realInRange: low >= high");
  return Gen<F>([low, high](Random &random, std::size_t) {
    return detail::floatTree(random.real(low, high)).filter([low, high](F v) {
      return v >= low && v < high;
    });
  });
}

/// One of `values`, shrinking toward the first.
template <typename T> Gen<T> elements(std::vector<T> values) {
  if (values.empty())
    throw std::invalid_argument("cest::gen::elements: no values");
  auto shared = std::make_shared<const std::vector<T>>(std::move(values));
  return Gen<T>([shared](Random &random, std::size_t) {
    return detail::integralTree(random.index(shared->size()), std::size_t(0))
        .map([shared](std::size_t i) { return (*shared)[i]; });
  });
}

template <typename T> Gen<T> elements(std::initializer_list<T> values) {
  return elements(std::vector<T>(values));
}

/// A value of one of the generators, picked at random.
template <typename T, typename... More>
Gen<T> oneOf(Gen<T> first, More... more) {
  static_assert((std::is_same_v<More, Gen<T>> && ...),
                "gen::oneOf: every generator must generate the same type");
  auto all = std::make_shared<const std::vector<Gen<T>>>(
      std::vector<Gen<T>>{std::move(first), std::move(more)...});
  return Gen<T>([all](Random &random, std::size_t size) {
    return (*all)[random.index(all->size())](random, size);
  });
}

template <typename T, typename F> auto map(const Gen<T> &gen, F f) {
  return gen.map(std::move(f));
}

template <typename T, typename P> Gen<T> filter(const Gen<T> &gen, P pred) {
  return gen.filter(std::move(pred));
}

/// Tuples of the generators' values; each component shrinks.
template <typename... T> Gen<std::tuple<T...>> tuple(Gen<T>... gens) {
  return Gen<std::tuple<T...>>([gens...](Random &random, std::size_t size) {
    std::tuple<Shrinkable<T>...> parts(gens(random, size)...);
    return detail::tupleTree(parts, std::index_sequence_for<T...>{});
  });
}

/// `T{a, b, ...}` from the generators' values: a struct or class whose
/// fields shrink. Fields are generated in order.
template <typename T, typename... A> Gen<T> build(Gen<A>... gens) {
  return tuple(std::move(gens)...).map([](const std::tuple<A...> &parts) {
    return std::apply([](const A &...a) { return T{a...}; }, parts);
  });
}

/// Containers of 0 to `size` elements of `element` (std::vector,
/// std::deque, std::list, std::set, ...); they shrink by removing
/// elements, then by shrinking them.
template <typename C, typename E> Gen<C> containerOf(Gen<E> element) {
  return Gen<C>([element](Random &random, std::size_t size) {
    const std::size_t count = random.integer<std::size_t>(0, size);
    std::vector<Shrinkable<E>> elements;
    elements.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
      elements.push_back(element(random, size));
    return detail::containerTree<C>(std::move(elements));
  });
}

template <typename E> Gen<std::vector<E>> vectorOf(Gen<E> element) {
  return containerOf<std::vector<E>>(std::move(element));
}

/// Printable ASCII characters (' ' to '~'), shrinking toward 'a'.
inline Gen<char> character() {
  return Gen<char>([](Random &random, std::size_t) {
    return detail::integralTree(random.integer<char>(' ', '~'), 'a')
        .filter([](char c) { return c >= ' ' && c <= '~'; });
  });
}

/// Strings of 0 to `size` characters of `chars` (printable ASCII by
/// default), shrinking toward "".
inline Gen<std::string> string(Gen<char> chars = character()) {
  return containerOf<std::string>(std::move(chars));
}

template <typename T> Gen<T> arbitrary();

/// std::nullopt one time in five, else a value of `value`.
template <typename T> Gen<std::optional<T>> optional(Gen<T> value) {
  return Gen<std::optional<T>>([value](Random &random, std::size_t size) {
    if (random.chance(0.2))
      return Shrinkable<std::optional<T>>(std::nullopt);
    const Shrinkable<T> inner = value(random, size);
    const auto some = inner.map([](const T &v) { return std::optional<T>(v); });
    return Shrinkable<std::optional<T>>(some.value(), [some]() {
      std::vector<Shrinkable<std::optional<T>>> out;
      out.push_back(Shrinkable<std::optional<T>>(std::nullopt));
      for (const auto &child : some.shrinks())
        out.push_back(child);
      return out;
    });
  });
}

} // namespace gen

/**
 * @brief Customisation point: the generator cest::forAll uses for a
 *        parameter of type T, and gen::arbitrary<T>(). Specialise it with a
 *        `static gen::Gen<T> make()`.
 *
 * @code
 * template <> struct cest::Arbitrary<Point> {
 *   static cest::gen::Gen<Point> make() {
 *     return cest::gen::build<Point>(cest::gen::inRange(-100, 100),
 *                                    cest::gen::inRange(-100, 100));
 *   }
 * };
 * @endcode
 */
template <typename T, typename Enable = void> struct Arbitrary {
  static_assert(sizeof(T) == 0,
                "cest: no generator for this type; specialise "
                "cest::Arbitrary<T> or pass a cest::gen generator to forAll");
};

namespace detail {
template <typename T>
inline constexpr bool IsCharType =
    std::is_same_v<T, char> || std::is_same_v<T, signed char> ||
    std::is_same_v<T, unsigned char>;
} // namespace detail

/// Integers: small ones (within ±size) most of the time, sometimes 0, ±1
/// or the limits, sometimes any value; they shrink toward 0.
template <typename I>
struct Arbitrary<
    I, std::enable_if_t<std::is_integral_v<I> && !std::is_same_v<I, bool> &&
                        !detail::IsCharType<I>>> {
  static gen::Gen<I> make() {
    return gen::Gen<I>([](gen::Random &random, std::size_t size) {
      constexpr I Min = std::numeric_limits<I>::min();
      constexpr I Max = std::numeric_limits<I>::max();
      I value;
      if (random.chance(0.05)) {
        const I special[] = {I(0), I(1), Min, Max,
                             std::is_signed_v<I> ? static_cast<I>(-1) : I(0)};
        value = special[random.index(5)];
      } else if (random.chance(0.1)) {
        value = random.integer(Min, Max);
      } else {
        const auto limit = static_cast<unsigned long long>(size);
        const I high = limit >= static_cast<unsigned long long>(Max)
                           ? Max
                           : static_cast<I>(limit);
        I low = I(0);
        if constexpr (std::is_signed_v<I>)
          low = static_cast<I>(-high);
        value = random.integer(low, high);
      }
      return gen::detail::integralTree(value, I(0));
    });
  }
};

/// Floating-point values within ±size, sometimes 0 or ±1; they shrink
/// toward 0 and integers.
template <typename F>
struct Arbitrary<F, std::enable_if_t<std::is_floating_point_v<F>>> {
  static gen::Gen<F> make() {
    return gen::Gen<F>([](gen::Random &random, std::size_t size) {
      F value;
      if (random.chance(0.05)) {
        const F special[] = {F(0), F(1), F(-1)};
        value = special[random.index(3)];
      } else {
        const F limit = static_cast<F>(size) + F(1);
        value = random.real(-limit, limit);
      }
      return gen::detail::floatTree(value);
    });
  }
};

template <> struct Arbitrary<bool> {
  static gen::Gen<bool> make() {
    return gen::Gen<bool>([](gen::Random &random, std::size_t) {
      const bool value = random.chance(0.5);
      return gen::Shrinkable<bool>(value, [value]() {
        std::vector<gen::Shrinkable<bool>> out;
        if (value)
          out.push_back(gen::Shrinkable<bool>(false));
        return out;
      });
    });
  }
};

template <typename C>
struct Arbitrary<C, std::enable_if_t<detail::IsCharType<C>>> {
  static gen::Gen<C> make() {
    return gen::character().map([](char c) { return static_cast<C>(c); });
  }
};

template <> struct Arbitrary<std::string> {
  static gen::Gen<std::string> make() { return gen::string(); }
};

template <typename T> struct Arbitrary<std::vector<T>> {
  static gen::Gen<std::vector<T>> make() {
    return gen::vectorOf(Arbitrary<T>::make());
  }
};

template <typename T> struct Arbitrary<std::optional<T>> {
  static gen::Gen<std::optional<T>> make() {
    return gen::optional(Arbitrary<T>::make());
  }
};

template <typename... T> struct Arbitrary<std::tuple<T...>> {
  static gen::Gen<std::tuple<T...>> make() {
    return gen::tuple(Arbitrary<T>::make()...);
  }
};

template <typename A, typename B> struct Arbitrary<std::pair<A, B>> {
  static gen::Gen<std::pair<A, B>> make() {
    return gen::build<std::pair<A, B>>(Arbitrary<A>::make(),
                                       Arbitrary<B>::make());
  }
};

namespace gen {
/// The generator of Arbitrary<T>.
template <typename T> Gen<T> arbitrary() { return Arbitrary<T>::make(); }
} // namespace gen

/// Options of one cest::forAll call; pass them first.
struct PropertyOptions {
  /// Cases to generate; 0 means `--property-cases`, or 100.
  int Cases = 0;
  /// At most this many successful shrink steps.
  int MaxShrinks = 1000;
  /// Fixes the seed of this call, whatever the run's seed.
  std::optional<std::uint64_t> Seed{};
};

namespace detail {

inline std::uint64_t splitMix(std::uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline std::uint64_t hashText(const std::string &text) {
  std::uint64_t h = 0xcbf29ce484222325ULL; // FNV-1a
  for (const char c : text) {
    h ^= static_cast<unsigned char>(c);
    h *= 0x100000001b3ULL;
  }
  return h;
}

/// The parameter types of a lambda or function, decayed.
template <typename F>
struct PropertyArgs : PropertyArgs<decltype(&F::operator())> {};
template <typename C, typename R, typename... A>
struct PropertyArgs<R (C::*)(A...) const> {
  using Types = std::tuple<std::decay_t<A>...>;
};
template <typename C, typename R, typename... A>
struct PropertyArgs<R (C::*)(A...)> {
  using Types = std::tuple<std::decay_t<A>...>;
};
template <typename C, typename R, typename... A>
struct PropertyArgs<R (C::*)(A...) const noexcept> {
  using Types = std::tuple<std::decay_t<A>...>;
};
template <typename C, typename R, typename... A>
struct PropertyArgs<R (C::*)(A...) noexcept> {
  using Types = std::tuple<std::decay_t<A>...>;
};
template <typename R, typename... A> struct PropertyArgs<R (*)(A...)> {
  using Types = std::tuple<std::decay_t<A>...>;
};
template <typename R, typename... A> struct PropertyArgs<R(A...)> {
  using Types = std::tuple<std::decay_t<A>...>;
};

template <typename Tuple> struct ArbitraryTuple;
template <typename... T> struct ArbitraryTuple<std::tuple<T...>> {
  static gen::Gen<std::tuple<T...>> make() {
    return gen::tuple(Arbitrary<T>::make()...);
  }
};

/// Run `fn` on `values`: the failure message and location, if it failed
/// (an expectation, a soft one, or any exception).
template <typename Fn, typename Tuple>
std::optional<std::pair<std::string, SourceLocation>>
checkProperty(const Fn &fn, const Tuple &values) {
  auto &soft = softState();
  const std::size_t before = soft.Failures.size();
  std::optional<std::pair<std::string, SourceLocation>> failure;
  try {
    std::apply(fn, values);
  } catch (const AssertionError &e) {
    failure.emplace(e.what(), e.where());
  } catch (const std::exception &e) {
    failure.emplace(std::string("threw: ") + e.what() +
                        contextLines(infoState().Unwound),
                    SourceLocation{});
  } catch (...) {
    failure.emplace("unknown throw" + contextLines(infoState().Unwound),
                    SourceLocation{});
  }
  infoState().Unwound.clear();
  if (soft.Failures.size() > before) {
    std::string joined;
    SourceLocation where = soft.Failures[before].Where;
    for (std::size_t i = before; i < soft.Failures.size(); ++i)
      joined += (joined.empty() ? "" : "\n") + soft.Failures[i].Message;
    soft.Failures.resize(before);
    if (failure)
      joined += "\n" + failure->first;
    else
      failure.emplace(joined, where);
    failure->first = joined;
  }
  return failure;
}

template <typename Fn, typename... T>
void runProperty(const PropertyOptions &options,
                 const gen::Gen<std::tuple<T...>> &generator, const Fn &fn) {
  Runner &runner = Runner::instance();
  const std::uint64_t seed =
      options.Seed ? *options.Seed : runner.propertySeed();
  // An explicit seed fixes the inputs; the run's seed is mixed with the
  // test and the call, so that each call gets its own inputs.
  const std::uint64_t stream =
      options.Seed
          ? splitMix(seed)
          : splitMix(seed ^ splitMix(hashText(runner.currentTestPath()) +
                                     runner.nextPropertyCall()));
  const int cases = options.Cases > 0 ? options.Cases : runner.propertyCases();

  for (int i = 0; i < cases; ++i) {
    gen::Random random(splitMix(stream + static_cast<std::uint64_t>(i)));
    const std::size_t size = static_cast<std::size_t>(i < 100 ? i : 100);
    gen::Shrinkable<std::tuple<T...>> current = generator(random, size);
    auto failure = checkProperty(fn, current.value());
    if (!failure)
      continue;

    // Greedy shrinking: move to the first simpler value that still fails.
    int shrinks = 0;
    bool progress = true;
    while (progress && shrinks < options.MaxShrinks) {
      progress = false;
      for (const auto &child : current.shrinks()) {
        if (auto f = checkProperty(fn, child.value())) {
          current = child;
          failure = std::move(f);
          ++shrinks;
          progress = true;
          break;
        }
      }
    }

    std::string message =
        "property failed after " + std::to_string(i + 1) + " case(s), shrunk " +
        std::to_string(shrinks) +
        " time(s)\n  counterexample: " + printArguments(current.value()) +
        "\n  seed: " + std::to_string(seed) +
        " (rerun with --seed=" + std::to_string(seed) + ")\n";
    std::string indented = "  ";
    for (const char c : failure->first) {
      indented += c;
      if (c == '\n')
        indented += "  ";
    }
    raiseFailure(AssertionError(message + indented, failure->second), false);
    return;
  }
}

template <typename T> struct IsGen : std::false_type {};
template <typename T> struct IsGen<gen::Gen<T>> : std::true_type {};

template <typename... Args>
void forAllDispatch(const PropertyOptions &options, Args &&...args) {
  static_assert(sizeof...(Args) >= 1, "cest::forAll needs a function");
  auto all = std::forward_as_tuple(args...);
  const auto &fn = std::get<sizeof...(Args) - 1>(all);
  using Fn = std::decay_t<decltype(fn)>;
  if constexpr (sizeof...(Args) == 1) {
    using Types = typename PropertyArgs<Fn>::Types;
    runProperty(options, ArbitraryTuple<Types>::make(), fn);
  } else {
    using Gens = decltype(std::make_tuple(std::declval<Args>()...));
    [&]<std::size_t... I>(std::index_sequence<I...>) {
      static_assert(
          (IsGen<std::decay_t<std::tuple_element_t<I, Gens>>>::value && ...),
          "cest::forAll(gen..., fn): every argument before the function "
          "must be a cest::gen generator");
      runProperty(options, gen::tuple(std::get<I>(all)...), fn);
    }(std::make_index_sequence<sizeof...(Args) - 1>{});
  }
}

} // namespace detail

/**
 * @brief Check `fn` on generated inputs: `forAll(fn)` generates one value
 *        per parameter with cest::Arbitrary, `forAll(gen..., fn)` uses the
 *        given generators. A first PropertyOptions sets the case count or
 *        seed. On a failure, the input is shrunk to a minimal
 *        counterexample and the test fails with it and the seed.
 */
template <typename First, typename... Rest>
void forAll(First &&first, Rest &&...rest) {
  if constexpr (std::is_same_v<std::decay_t<First>, PropertyOptions>) {
    detail::forAllDispatch(first, std::forward<Rest>(rest)...);
  } else {
    detail::forAllDispatch(PropertyOptions{}, std::forward<First>(first),
                           std::forward<Rest>(rest)...);
  }
}

} // namespace cest

#endif // CEST_PROPERTY_HPP
