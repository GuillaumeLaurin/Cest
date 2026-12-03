#ifndef CORE_HPP
#define CORE_HPP
// -*- C++ -*- Header-only

/**
 * @file include/core.hpp
 * This is the core of the Cest testing library.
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

#include "cest/utils/test_path.hpp"

#include "cest/cli.hpp"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_WIN32) || defined(_WIN64)
#include <windows.h>
#endif // defined(_WIN32) || defined(_WIN64)

namespace cest {

namespace detail {

inline bool endsWith(const std::string &str, const std::string &suffix) {
  if (str.length() < suffix.length())
    return false;
  return str.compare(str.length() - suffix.length(), suffix.length(), suffix) ==
         0;
}
} // namespace detail

/**
 * @brief Error that we raise when assertion failed.
 */
struct AssertionError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

namespace detail {
/**
 * @brief Converts safely a type T to string if the type is streamable
 * @returns a string
 */
template <typename T> struct is_pair : std::false_type {};
template <typename A, typename B>
struct is_pair<std::pair<A, B>> : std::true_type {};
template <typename T> inline constexpr bool is_pair_v = is_pair<T>::value;

template <typename T>
concept StringLike = std::is_convertible_v<const T &, std::string_view>;

template <typename T> std::string toStringSafe(const T &v) {
  if constexpr (is_container_v<T> && !std::is_same_v<T, std::string>) {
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
  } else if constexpr (is_streamable<T>::value) {
    std::ostringstream os;
    os << v;
    return os.str();
  } else if constexpr (std::is_same_v<T, bool>) {
    return v ? "true" : "false";
  } else if constexpr (std::is_same_v<T, char>) {
    return std::string(1, v);
  } else if constexpr (std::is_arithmetic_v<T>) {
    return std::to_string(v);
  } else if constexpr (std::is_convertible_v<T, std::string>) {
    return std::string(v);
  } else {
    return "<non-printable>";
  }
}

} // namespace detail

template <typename T> class PartialType {
  struct FieldCheck {
    std::function<bool(const T &)> predicate;
    std::function<std::string(const T &)> describe;
  };

public:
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

template <typename Actual, typename Derived> class AbsExpectation {
public:
  AbsExpectation(Actual value, bool negated = false)
      : Value(value), Negated(negated) {}

  virtual ~AbsExpectation() = default;

  Derived Not() const { return Derived(this->Value, !this->Negated); }

protected:
  Actual Value;
  bool Negated;

  /// `details` is an optional explanation (a diff) printed on the lines after
  /// the `expect(...).matcher(...)` summary.
  void fail(const char *matcher, const std::string &expected,
            const std::string &details = std::string()) const {
    std::ostringstream os;
    os << "expect(" << detail::truncateValue(detail::toStringSafe(this->Value))
       << ")" << (this->Negated ? ".not." : ".") << matcher << "("
       << detail::truncateValue(expected) << ")";
    if (!details.empty())
      os << "\n  " << details;
    throw AssertionError(os.str());
  }
};

template <typename Actual>
class Expectation : public AbsExpectation<Actual, Expectation<Actual>> {
public:
  Expectation(Actual value, bool negated = false)
      : AbsExpectation<Actual, Expectation<Actual>>(value, negated) {}

  template <typename Expected> void toBe(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = (std::memcmp(&this->Value, &expected, sizeof(Actual)) == 0);
    } else {
      eq = (this->Value == expected);
    }
    if (eq == this->Negated)
      this->fail("toBe", detail::toStringSafe(expected), diffFor(expected));
  }

  template <typename Expected> void toEqual(const Expected &expected) const {
    bool eq;
    if constexpr (std::is_floating_point_v<Actual> &&
                  std::is_floating_point_v<Expected>) {
      eq = (std::memcmp(&this->Value, &expected, sizeof(Actual)) == 0);
    } else {
      eq = (this->Value == expected);
    }
    if (eq == this->Negated)
      this->fail("toEqual", detail::toStringSafe(expected), diffFor(expected));
  }

  template <typename Expected>
  void toStrictEqual(const Expected &expected) const {
    using A = std::remove_cv_t<std::remove_reference_t<Actual>>;
    using E = std::remove_cv_t<std::remove_reference_t<Expected>>;

    if constexpr (!std::is_same_v<A, E>) {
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

  void toBeTruthy() const {
    bool t = static_cast<bool>(this->Value);
    if (t == this->Negated)
      this->fail("toBeTruthy", "truthy value");
  }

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
  void toBeGreaterThan(const Expected &expected) const {
    bool r = (this->Value > expected);
    if (r == this->Negated)
      this->fail("toBeGreaterThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  void toBeGreaterThanOrEqual(const Expected &expected) const {
    bool r = (this->Value >= expected);
    if (r == this->Negated)
      this->fail("toBeGreaterThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  void toBeLessThan(const Expected &expected) const {
    bool r = (this->Value < expected);
    if (r == this->Negated)
      this->fail("toBeLessThan", detail::toStringSafe(expected));
  }

  template <typename Expected,
            std::enable_if_t<std::is_arithmetic_v<Actual> &&
                                 std::is_arithmetic_v<Expected>,
                             int> = 0>
  void toBeLessThanOrEqual(const Expected &expected) const {
    bool r = (this->Value <= expected);
    if (r == this->Negated)
      this->fail("toBeLessThanOrEqual", detail::toStringSafe(expected));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  void toBeCloseTo(const float &expected, const uint8_t &precision = 2) {
    float tolerance = std::pow(10.f, static_cast<float>(-precision)) / 2.0f;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  void toBeCloseTo(const double &expected, const uint8_t &precision = 2) {
    double tolerance = std::pow(10.0, -static_cast<int>(precision)) / 2.0;
    bool r = std::abs(this->Value - expected) < tolerance;
    if (r == this->Negated)
      this->fail("toBeCloseTo", detail::toStringSafe(expected) + " ±" +
                                    detail::toStringSafe(tolerance));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  void toBeNaN() {
    bool r = std::isnan(this->Value);
    if (r == this->Negated)
      this->fail("toBeNaN", "NaN");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
  void toBeFinite() {
    bool r = std::isfinite(this->Value);
    if (r == this->Negated)
      this->fail("toBeFinite", "finite");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_floating_point_v<A>, int> = 0>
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
  void toMatch(const std::string &sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + sub + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  void toMatch(const char *sub) {
    bool r = std::string(this->Value).find(sub) != std::string::npos;
    if (r == this->Negated)
      this->fail("toMatch", "\"" + std::string(sub) + "\"");
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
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
  void toStartWith(const std::string &prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  void toStartWith(const char *prefix) {
    bool r = std::string(this->Value).rfind(prefix, 0) == 0;
    if (r == this->Negated)
      this->fail("toStartWith", detail::toStringSafe(prefix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
  void toEndWith(const std::string &suffix) {
    bool r = detail::endsWith(std::string(this->Value), suffix);
    if (r == this->Negated)
      this->fail("toEndWith", detail::toStringSafe(suffix));
  }

  template <typename A = Actual,
            std::enable_if_t<std::is_convertible_v<A, std::string>, int> = 0>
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
  void toContain(const Needle &needle) const {
    bool found = false;
    for (const auto &actual : this->Value) {
      if (actual == needle) {
        found = true;
        break;
      }
    }
    if (found == this->Negated)
      this->fail("toContain", detail::toStringSafe(needle));
  }

  template <typename A = Actual, std::enable_if_t<is_container_v<A>, int> = 0>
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
  void toBeEmpty() {
    bool r = this->Value.empty();

    if (r == this->Negated)
      this->fail("toBeEmpty",
                 "size=" + detail::toStringSafe(this->Value.size()));
  }

  //
  // Partial Object Matchers
  //

  void toMatchObject(const PartialType<Actual> &partial) const {
    auto failure = partial.firstFailure(this->Value);
    bool res = !failure.has_value();
    if (res == this->Negated)
      this->fail("toMatchObject", failure.value_or(""));
  }

private:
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
      return a == b;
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

class ThrowingExpectation : public AbsExpectation<Void, ThrowingExpectation> {
public:
  ThrowingExpectation(Void value, bool negated = false)
      : AbsExpectation<Void, ThrowingExpectation>(value, negated) {}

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
      throw AssertionError(os.str());
    }
  }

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
      throw AssertionError(os.str());
    }
  }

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
      throw AssertionError(os.str());
    }
  }
};

template <typename T> Expectation<T> expect(T value) {
  return Expectation<T>(std::move(value));
}

inline ThrowingExpectation expect(Void value) {
  return ThrowingExpectation(std::move(value));
}

class Runner {
public:
  static Runner &instance() {
    static Runner r;
    return r;
  }

  void addReporter(std::shared_ptr<reporters::IReporter> reporter) {
    Reporters.push_back(std::move(reporter));
  }

  void clearReporters() { Reporters.clear(); }

  void beginDescribe(const std::string &name) {
    utils::Suite s;
    s.Name = name;
    s.Skipped = currentSuite().Skipped;
    Stack.push_back(std::move(s));
  }

  void skipSuite() { currentSuite().Skipped = true; }

  void focusSuite() { currentSuite().Focussed = true; }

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
    TestSuiteFileStack.push_back(file);
    TestSuiteRootMarkers.push_back(Root.Children.size());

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

  void endTestSuiteFile() {
    std::size_t startIdx = TestSuiteRootMarkers.back();
    TestSuiteRootMarkers.pop_back();
    std::string file = TestSuiteFileStack.back();
    TestSuiteFileStack.pop_back();

    utils::Suite *existing = nullptr;
    for (std::size_t i = 0; i < startIdx; ++i) {
      if (Root.Children[i].IsTestSuiteRoot && Root.Children[i].File == file) {
        existing = &Root.Children[i];
        break;
      }
    }

    if (existing != nullptr) {
      for (std::size_t i = startIdx; i < Root.Children.size(); ++i) {
        existing->Children.push_back(std::move(Root.Children[i]));
        if (existing->Children.back().Focussed ||
            existing->Children.back().HasFocussedDescendant) {
          existing->HasFocussedDescendant = true;
        }
      }
      Root.Children.resize(startIdx);
      return;
    }

    utils::Suite wrapper;
    wrapper.File = std::move(file);
    wrapper.IsTestSuiteRoot = true;
    for (std::size_t i = startIdx; i < Root.Children.size(); ++i) {
      wrapper.Children.push_back(std::move(Root.Children[i]));
      if (wrapper.Children.back().Focussed ||
          wrapper.Children.back().HasFocussedDescendant) {
        wrapper.HasFocussedDescendant = true;
      }
    }
    Root.Children.resize(startIdx);
    Root.Children.push_back(std::move(wrapper));
  }

  void addTest(const std::string &name, Void function) {
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped});
  }

  void skipTest(const std::string &name, Void function) {
    currentSuite().Tests.push_back({name, function, true});
  }

  void focusTest(const std::string &name, Void function) {
    bool isSkipped = currentSuite().Skipped;
    currentSuite().Tests.push_back({name, function, isSkipped, true});
  }

  void addBeforeAll(Void function) {
    currentSuite().BeforeAll.push_back(function);
  }

  void addAfterAll(Void function) {
    currentSuite().AfterAll.push_back(function);
  }

  void addBeforeEach(Void function) {
    currentSuite().BeforeEach.push_back(function);
  }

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
   * @throws std::regex_error if `useRegex` is set and `pattern` is invalid.
   */
  void setFilter(const std::string &pattern, bool useRegex = false) {
    FilterPattern = pattern;
    FilterIsRegex = useRegex;
    FilterRegex = useRegex ? std::regex(pattern) : std::regex();
  }

  /// Exit codes returned by run().
  enum ExitCode : int {
    ExitOk = 0,         ///< Every test passed.
    ExitTestFailed = 1, ///< At least one test failed.
    ExitNothingRan = 2, ///< Bad command line, or the filter matched nothing.
    ExitHookThrew = 3,  ///< A hook threw and no test failed.
  };

  /**
   * @brief Run with command-line options (see cest/cli.hpp for the flags).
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

    if (!opts.Filter.empty()) {
      try {
        setFilter(opts.Filter, opts.Regex);
      } catch (const std::regex_error &e) {
        std::cerr << "cest: invalid regular expression '" << opts.Filter
                  << "': " << e.what() << "\n";
        return ExitNothingRan;
      }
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
      auto console = std::make_shared<reporters::ConsoleReporter>();
      console->setSlowThreshold(
          std::chrono::milliseconds(opts.SlowThresholdMs));
      addReporter(console);
    }
    if (opts.SummaryOnly && !hasSummary)
      addReporter(std::make_shared<reporters::SummaryReporter>());

    return run();
  }

  /// @return See ExitCode.
  int run() {
    if (Reporters.empty()) {
      Reporters.push_back(std::make_shared<reporters::ConsoleReporter>());
    }

    Passed = Failed = Skipped = 0;
    HookErrorCount = 0;
    HasFocus = false;

    for (const auto &warning : DuplicateSuiteWarnings)
      std::cerr << "cest: warning: " << warning << '\n';
    DuplicateSuiteWarnings.clear();

    const bool filtering = !FilterPattern.empty();
    int excluded = 0;
    if (filtering)
      excluded = applyFilter(Root, "");

    dryRun(Root);

    for (const auto &r : Reporters)
      r->onRunStart(/*seed=*/0, /*passed=*/true);

    if (HasFocus) {
      for (const auto &r : Reporters)
        r->onFocussed();
    }

    runSuite(Root, 0, {}, {});

    if (filtering) {
      for (const auto &r : Reporters)
        r->onFiltered(excluded);
    }

    for (const auto &r : Reporters)
      r->onRunEnd(Passed, Failed, Skipped);

    if (Failed > 0)
      return ExitTestFailed;
    if (HookErrorCount > 0)
      return ExitHookThrew;
    if (filtering && Passed + Skipped == 0)
      return ExitNothingRan;
    return ExitOk;
  }

private:
  std::string FilterPattern;
  bool FilterIsRegex = false;
  std::regex FilterRegex;

  utils::Suite Root;
  std::vector<utils::Suite> Stack;
  std::vector<std::shared_ptr<reporters::IReporter>> Reporters;
  std::vector<std::string> TestSuiteFileStack;
  std::vector<std::size_t> TestSuiteRootMarkers;
  std::set<std::string> SeenSuiteNames;
  std::vector<std::string> DuplicateSuiteWarnings;

  /// `"My suite"` -> `My suite`; anything else is returned unchanged.
  static std::string unquote(const std::string &text) {
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"')
      return text.substr(1, text.size() - 2);
    return text;
  }

  int Passed = 0, Failed = 0, Skipped = 0;
  int HookErrorCount = 0;
  bool HasFocus = false;

  Runner() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
  }

  utils::Suite &currentSuite() { return Stack.empty() ? Root : Stack.back(); }

  using HookList = std::vector<Void>;

  /// Run every hook in `hooks`. If any throw, dispatch onHookError to all
  /// reporters and return false. The first failure's message is written to
  /// `errOut`.
  bool runHooks(const HookList &hooks, const utils::Suite &owner,
                const std::string &hookName, std::string &errOut) {
    bool ok = true;
    for (const auto &h : hooks) {
      try {
        h();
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

  void runSuite(const utils::Suite &s, int depth, HookList inheritedBeforeEach,
                HookList inheritedAfterEach) {
    if (HasFocus && !s.Focussed && !s.HasFocussedDescendant) {
      return;
    }

    // Notify reporters that we're entering this suite. The synthetic Root
    // suite (no name, no IsTestSuiteRoot) is silent — we don't fire events
    // for it because reporters don't need to know about it.
    bool isReportable = !s.Name.empty() || s.IsTestSuiteRoot;
    if (isReportable) {
      for (const auto &r : Reporters)
        r->onSuiteStart(s, depth);
    }

    int childDepth = isReportable ? depth + 1 : depth;
    // The IsTestSuiteRoot wrapper is transparent to indentation: its children
    // appear at the same logical depth as if the wrapper didn't exist.
    if (s.IsTestSuiteRoot)
      childDepth = depth;

    // beforeAll
    std::string hookErr;
    if (!s.Skipped) {
      runHooks(s.BeforeAll, s, "beforeAll", hookErr);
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
      if (HasFocus && !s.Skipped && !s.Focussed && !t.Focussed) {
        continue;
      }

      if (t.Skipped) {
        for (const auto &r : Reporters)
          r->onTestSkip(t);
        ++Skipped;
        continue;
      }

      bool ok = true;
      std::string errMsg;
      std::string beforeEachErr;

      const auto start = std::chrono::steady_clock::now();

      if (!runHooks(effectiveBefore, s, "beforeEach", beforeEachErr)) {
        ok = false;
        errMsg = beforeEachErr;
      }

      if (ok) {
        try {
          t.Function();
        } catch (const AssertionError &e) {
          ok = false;
          errMsg = e.what();
        } catch (const std::exception &e) {
          ok = false;
          errMsg = std::string("threw: ") + e.what();
        } catch (...) {
          ok = false;
          errMsg = "unknown throw";
        }
      }

      std::string afterEachErr;
      if (!runHooks(effectiveAfter, s, "afterEach", afterEachErr)) {
        if (ok) {
          ok = false;
          errMsg = afterEachErr;
        }
      }

      // The measured time covers the test body and its beforeEach /
      // afterEach hooks.
      const auto end = std::chrono::steady_clock::now();
      const auto duration =
          std::chrono::duration_cast<std::chrono::nanoseconds>(end - start);

      if (ok) {
        for (const auto &r : Reporters)
          r->onTestPass(t, duration);
        ++Passed;
      } else {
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
      runSuite(c, childDepth, childBefore, childAfter);
    }

    // afterAll
    if (!s.Skipped) {
      std::string afterAllErr;
      runHooks(s.AfterAll, s, "afterAll", afterAllErr);
    }

    if (isReportable) {
      for (const auto &r : Reporters)
        r->onSuiteEnd(s, depth);
    }
  }

  bool matchesFilter(const std::string &path) const {
    if (FilterIsRegex)
      return std::regex_search(path, FilterRegex);
    return path.find(FilterPattern) != std::string::npos;
  }

  /// Remove every test that does not match the filter, and the suites left
  /// empty by that. Returns the number of tests removed. Runs before dryRun
  /// so that focus (`.only`) is resolved among the surviving tests only.
  int applyFilter(utils::Suite &s, const std::string &prefix) {
    const std::string path = utils::joinTestPath(prefix, s.Name);
    int excluded = 0;

    std::vector<utils::TestCase> keptTests;
    for (auto &t : s.Tests) {
      if (matchesFilter(utils::joinTestPath(path, t.Name)))
        keptTests.push_back(std::move(t));
      else
        ++excluded;
    }
    s.Tests = std::move(keptTests);

    std::vector<utils::Suite> keptChildren;
    for (auto &c : s.Children) {
      excluded += applyFilter(c, path);
      if (!c.Tests.empty() || !c.Children.empty())
        keptChildren.push_back(std::move(c));
    }
    s.Children = std::move(keptChildren);

    return excluded;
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

namespace methods {

class Block {
public:
  virtual ~Block() = default;

  virtual void operator()(const std::string &name, const Void &body) = 0;

  virtual void skip(const std::string &name, const Void &body) = 0;

  virtual void only(const std::string &name, const Void &body) = 0;
};

class It : public cest::methods::Block {
public:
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

class Describe : public cest::methods::Block {
public:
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

inline cest::methods::Describe describe;
inline cest::methods::It it;

inline void beforeAll(Void function) {
  Runner::instance().addBeforeAll(std::move(function));
}

inline void afterAll(Void function) {
  Runner::instance().addAfterAll(std::move(function));
}

inline void beforeEach(Void function) {
  Runner::instance().addBeforeEach(std::move(function));
}

inline void afterEach(Void function) {
  Runner::instance().addAfterEach(std::move(function));
}

#define CEST_CAT_(a, b) a##b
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
#define TEST_SUITE(Name) CEST_TEST_SUITE_IMPL(Name, __COUNTER__)
} // namespace cest

#define CEST_MATCHER(Name, Type, Predicate, Description)                       \
  struct CEST_CAT(Tag_, Name) {};                                              \
  namespace cest {                                                             \
  template <>                                                                  \
  struct has_matcher<Type, CEST_CAT(Tag_, Name)> : std::true_type {};          \
  class CEST_CAT(Expectation, Name) : public Expectation<Type> {               \
  public:                                                                      \
    CEST_CAT(Expectation, Name)(Type value, bool negated = false)              \
        : Expectation<Type>(value, negated) {}                                 \
                                                                               \
    CEST_CAT(Expectation, Name) Not() const {                                  \
      return CEST_CAT(Expectation, Name)(this->Value, !this->Negated);         \
    }                                                                          \
                                                                               \
    void Name() const {                                                        \
      auto pred = Predicate;                                                   \
      bool r = pred(this->Value);                                              \
      if (r == this->Negated)                                                  \
        this->fail(#Name, Description);                                        \
    }                                                                          \
  };                                                                           \
                                                                               \
  template <HasMatcher<CEST_CAT(Tag_, Name)> T>                                \
  inline CEST_CAT(Expectation, Name) expect(T value) {                         \
    return CEST_CAT(Expectation, Name)(std::move(value));                      \
  }                                                                            \
  }

#ifdef CEST_MAIN
int main(int argc, char **argv) {
  return ::cest::Runner::instance().run(argc, argv);
}
#endif // CEST_MAIN

#endif // CORE_HPP