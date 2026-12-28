# cest

[![CI](https://github.com/GuillaumeLaurin/Cest/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/GuillaumeLaurin/Cest/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/GuillaumeLaurin/Cest?include_prereleases&sort=semver)](https://github.com/GuillaumeLaurin/Cest/releases)
[![Coverage (Clang)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=clang&label=coverage%20%28clang%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (GCC)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=gcc&label=coverage%20%28gcc%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (macOS Clang)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=macos-clang&label=coverage%20%28macOS%20clang%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (MSVC)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=msvc&label=coverage%20%28msvc%2C%20lines%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)

A header-only C++20 test library inspired by Jest, with `describe` / `it` / `expect`, lifecycle hooks, and a two-tier mocking module — **without inheritance**.

The API reference, generated with Doxygen from the comments of `include/`, is
published at <https://guillaumelaurin.github.io/Cest/> for every release. To
build it locally (Doxygen required, Graphviz optional for the class and include
graphs):

```bash
cmake -B build -DCEST_BUILD_DOCS=ON
cmake --build build --target docs   # then open build/docs/html/index.html
```

What changed in each release is in [CHANGELOG.md](CHANGELOG.md).

## Overview

```cpp
#define CEST_MAIN
#include "cest.hpp"

using namespace cest;

TEST_SUITE(Math) {
    describe("addition", [] {
        it("adds two numbers", [] {
            expect(2 + 2).toBe(4);
        });
    });
}
```

Compile with `-std=c++20 -I include`, run the binary, and you get Jest-style coloured output.

## Matchers

## Custom matchers
 
`CEST_MATCHER` lets you define your own type-specific matchers once and reuse
them anywhere in your test suite with the same `expect(...).myMatcher()` syntax
as built-in matchers.
 
### Syntax
 
```cpp
CEST_MATCHER(Name, Type, Predicate, Description);
```
 
| Parameter     | What to pass                                                                 |
|---------------|------------------------------------------------------------------------------|
| `Name`        | The matcher method name (used as `expect(x).Name()`).                        |
| `Type`        | The exact C++ type the matcher targets (e.g. `int`, `std::string`).          |
| `Predicate`   | A callable `(const Type &) -> bool`. A lambda is the usual choice.           |
| `Description` | A string literal shown in the failure message as the "expected" value.       |
 
The macro must be placed at namespace scope, outside any function, `describe`,
or `TEST_SUITE` block. Include `<cest/core.hpp>` before using it.
 
### Basic example
 
```cpp
#include <cest/core.hpp>
#include <string>
 
// Define once — available in every TEST_SUITE in this translation unit.
CEST_MATCHER(isEven, int, [](int n) { return n % 2 == 0; }, "even number");
 
CEST_MATCHER(
    isPalindrome, std::string,
    [](const std::string &s) {
      std::string r(s.rbegin(), s.rend());
      return s == r;
    },
    "palindrome string");
 
TEST_SUITE("Custom matcher demo") {
  cest::describe("isEven", [] {
    cest::it("passes for an even integer",
             [] { cest::expect(4).isEven(); });
 
    cest::it("fails for an odd integer", [] {
      cest::expect(cest::Void([] { cest::expect(3).isEven(); })).toThrow();
    });
  });
 
  cest::describe("isPalindrome", [] {
    cest::it("passes for 'racecar'",
             [] { cest::expect(std::string("racecar")).isPalindrome(); });
    cest::it("fails for 'hello'", [] {
      cest::expect(cest::Void([] {
        cest::expect(std::string("hello")).isPalindrome();
      })).toThrow();
    });
  });
}
```
 
### Negation with `.Not()`
 
Custom matchers compose with `.Not()` exactly like built-in ones:
 
```cpp
CEST_MATCHER(isEven, int, [](int n) { return n % 2 == 0; }, "even number");
 
cest::expect(7).Not().isEven();   // passes — 7 is not even
 
// Negated failure:
cest::expect(cest::Void([] {
  cest::expect(2).Not().isEven(); // throws — 2 IS even
})).toThrow();
```
 
### Failure messages
 
When a custom matcher fails it throws a `cest::AssertionError` whose `what()`
string follows the same pattern as built-in matchers:
 
```
expect(<value>).<Name>(<Description>)       // positive failure
expect(<value>).not.<Name>(<Description>)   // negated failure
```
 
Example for `isEven` on value `3`:
 
```
expect(3).isEven(even number)
```

Like every failure, it is followed by the file and line of the `expect()` call
(see [Where an assertion failed](#where-an-assertion-failed)).
 
### Coexistence with built-in matchers
 
Registering a custom matcher for a type that already has built-in matchers (such
as `int` or `std::string`) does **not** shadow the built-ins. Both overloads
remain available:
 
```cpp
CEST_MATCHER(isEven, int, [](int n) { return n % 2 == 0; }, "even number");
 
cest::expect(42).isEven();   // custom matcher
cest::expect(42).toBe(42);   // built-in matcher — still works
```
 
### Several matchers for one type

Any number of custom matchers (up to 64) can be defined for the same type, and
all of them are available on `expect(value)`, together with the built-ins:

```cpp
CEST_MATCHER(isEven, int, [](int n) { return n % 2 == 0; }, "even number");
CEST_MATCHER(isOdd, int, [](int n) { return n % 2 != 0; }, "odd number");

cest::expect(4).isEven();
cest::expect(3).isOdd();
cest::expect(3).Not().isEven();
```

Each `CEST_MATCHER` builds on the matchers defined before it for that type.
Define them all before the first `expect()` on that type in a translation
unit, which is what a shared header (below) or the top of the file gives you.
 
### Matchers with arguments

`CEST_MATCHER_ARGS` defines a matcher that takes arguments. It has one more parameter than `CEST_MATCHER`: the matcher's parameter list, in parentheses. The predicate receives the value, then the arguments.

```cpp
CEST_MATCHER_ARGS(toBeWithin, int, (int low, int high),
                  [](int v, int low, int high) { return low <= v && v <= high; },
                  "value within range");

CEST_MATCHER_ARGS(toHaveStatus, Response, (int status),
                  [](const Response &r, int status) { return r.Status == status; },
                  "HTTP status");

cest::expect(5).toBeWithin(1, 10);
cest::expect(42).Not().toBeWithin(1, 10);
cest::expect(response).toHaveStatus(404);
```

- The arguments are converted to the parameter types and stored, so `toHaveStatus(200, "ok")` works with a `(int status, std::string body)` list.
- A failure prints them like values, followed by the description:

  ```
  expect(42).toBeWithin(1, 10)
    value within range
  ```

- Matchers with and without arguments stack on the same type, in any order, like several `CEST_MATCHER`s do (see above).

### Sharing matchers across files
 
Because `CEST_MATCHER` defines its expectation class at namespace scope,
the cleanest way to share a matcher across multiple translation units is to put
its definition in its own header and `#include` that header wherever needed:
 
```
// matchers/is_even.hpp
#pragma once
#include <cest/core.hpp>
CEST_MATCHER(isEven, int, [](int n) { return n % 2 == 0; }, "even number");
```
 
Guard the header with `#pragma once` (or a traditional include guard) to prevent
multiple-definition errors when the header is included from more than one file in
the same translation unit.

### Equality

`toBe(expected)` — passes if `value == expected` (using `operator==`). Two C strings (`char *` / `const char *`, string literals included) are compared by content, not by address: `expect(s.c_str()).toBe("abc")` passes when `s` holds `"abc"`. A null pointer equals only another null pointer, and prints as `nullptr`. The same applies to `toEqual`, `toStrictEqual` (a string literal and a `const char *` count as the same type) and `toContain`. Two floating-point values are compared in their common type: `expect(0.5f).toBe(0.5)` passes, `NaN` equals `NaN`, and `0.0` does not equal `-0.0`.

`expect(value)` does not copy an lvalue: it refers to it for the duration of the `expect(...).matcher(...)` expression, so move-only types (`std::unique_ptr`) and large containers can be checked directly. A temporary (`expect(f())`) is kept alive by the expectation. If you store the expectation (`auto e = expect(x);`), `x` must outlive it.

`toEqual(expected)` — alias for `toBe`; use when the intent is deep-value equality rather than identity.

`toStrictEqual(expected)` — passes if both the **type** and the **value** are identical. Unlike `toBe` and `toEqual`, this matcher fails immediately when `Actual` and `Expected` are different types (after stripping cv-qualifiers and references), even if the values would compare equal via `operator==`. When both types match, it performs a recursive `deepEqual` — the same element-wise comparison used internally by container matchers. For containers, the error message includes the index of the first mismatching element or a size-mismatch note.

```cpp
// Type match — value compared with deepEqual
expect(std::vector<int>{1, 2, 3}).toStrictEqual(std::vector<int>{1, 2, 3}); // passes
expect(std::vector<int>{1, 2, 3}).toStrictEqual(std::vector<int>{1, 2, 9}); // fails: mismatch at index 2

// Type mismatch — fails immediately, no value comparison
int i = 1;
long l = 1;
expect(i).Not().toStrictEqual(l); // passes: int != long

// Nested containers
std::vector<std::vector<int>> a = {{1, 2}, {3, 4}};
std::vector<std::vector<int>> b = {{1, 2}, {3, 4}};
expect(a).toStrictEqual(b); // passes

// Negation
expect(std::vector<int>{1, 2}).Not().toStrictEqual(std::vector<int>{1, 9}); // passes
```

> **Note:** The type check uses `std::is_same` after `std::remove_cv_t<std::remove_reference_t<T>>`. Two types that are identical after stripping qualifiers (e.g. `const int` and `int`) are considered the same type.

### Truthiness

`toBeTruthy()` — passes if `static_cast<bool>(value)` is `true`.

`toBeFalsy()` — passes if `static_cast<bool>(value)` is `false`.

### Ordering

`toBeGreaterThan(expected)` — passes if `value > expected`.

`toBeGreaterThanOrEqual(expected)` — passes if `value >= expected`.

`toBeLessThan(expected)` — passes if `value < expected`.

`toBeLessThanOrEqual(expected)` — passes if `value <= expected`.

### Floating-point

`toBeCloseTo(expected, precision = 2)` — passes if `|value - expected| < 10^(-precision) / 2`. The default precision of `2` matches two decimal places (tolerance of `0.005`). Overloads are provided for both `float` and `double`.

```cpp
expect(0.1 + 0.2).toBeCloseTo(0.3);          // precision 2 (default)
expect(1.0 / 3.0).toBeCloseTo(0.333, 3);     // precision 3
```

`toBeCloseTo` counts decimal places, which does not suit very large or very small values. Three matchers take the tolerance that fits, as Catch2's `WithinAbs`, `WithinRel` and `WithinULP` do:

| Matcher | Passes when |
|---|---|
| `toBeWithinAbsolute(expected, margin)` | `\|value - expected\| <= margin` |
| `toBeWithinRelative(expected, epsilon)` | `\|value - expected\| <= epsilon * max(\|value\|, \|expected\|)` |
| `toBeWithinUlps(expected, n)` | at most `n` representable values lie between them |

```cpp
expect(0.1 + 0.2).toBeWithinAbsolute(0.3, 1e-12);
expect(orbit.radius()).toBeWithinRelative(1.496e11, 1e-6);
expect(std::sqrt(2.0) * std::sqrt(2.0)).toBeWithinUlps(2.0, 4);
expect(results).toBeWithinUlps(std::vector<double>{1, 2, 3}, 2);  // element by element
```

- **Types:** `float`, `double` and `long double`, and containers of them, compared element by element with a container of expected values (a size difference fails). The expected value is converted to the type of the actual value.
- **Edge cases:** `+0` and `-0` are equal (0 ULPs apart), subnormals count as representable values, and values of opposite signs are as many ULPs apart as both are from 0. NaN is never within a tolerance; an infinity is only within one of itself.
- **Messages** show both values at full precision and the distance:

```text
expect(1).toBeWithinUlps(1, 4)
  actual:   1.0000000000000011
  expected: 1
  distance: 5 ULP(s)
```

For a container, the message names the first element out of tolerance (`element [1]: 2.5 vs 2, distance 0.5`).

`toBeNaN()` — passes if the value satisfies `std::isnan`.

`toBeFinite()` — passes if the value satisfies `std::isfinite`.

`toBeInfinite()` — passes if the value satisfies `std::isinf`.

```cpp
expect(std::numeric_limits<double>::quiet_NaN()).toBeNaN();
expect(42.0).toBeFinite();
expect(std::numeric_limits<double>::infinity()).toBeInfinite();
```

### String

These matchers are only available when `Actual` is convertible to `std::string`. They will not compile for numeric or other non-string types.

`toMatch(substring)` — passes if the string contains the given substring. Accepts `std::string` or `const char *`.

`toMatch(regex)` — passes if the string matches the given `cest::Regex`. The pattern is preserved for readable error messages.

`toStartWith(prefix)` — passes if the string begins with the given prefix. Accepts `std::string` or `const char *`.

`toEndWith(suffix)` — passes if the string ends with the given suffix. Accepts `std::string` or `const char *`.

```cpp
expect(std::string("hello world")).toMatch("world");
expect(std::string("hello world")).toMatch(cest::Regex{"^hello"});
expect(std::string("hello world")).toStartWith("hello");
expect(std::string("hello world")).toEndWith("world");

expect(std::string("hello")).Not().toMatch("xyz");
expect(std::string("hello world")).Not().toStartWith("world");
```

### Containers
 
These matchers are available for any type that satisfies the internal `is_container` concept: it must expose `value_type`, `begin()`, `end()`, and `size()`. This covers `std::vector`, `std::array`, `std::map`, `std::set`, `std::string`, and similar types.
 
`toContain(needle)` — passes if any element in the container compares equal to `needle` using `operator==`.
 
For `std::map`, the element type is `std::pair<const K, V>`, so `needle` must be a pair:
 
```cpp
std::map<std::string, int> m = {{"a", 1}, {"b", 2}};
expect(m).toContain(std::pair<const std::string, int>{"b", 2});
```
 
For `std::string`, the element type is `char`, so `toContain` searches for a single character. Use `toMatch` for substring search.
 
`toContainEqual(expected)` — passes if any element in the container compares equal to `expected` using `deepEqual`, which recurses into nested containers. `Expected` must be convertible to the container's `value_type`.
 
```cpp
std::vector<std::vector<int>> v = {{1, 2}, {3, 4}};
expect(v).toContainEqual(std::vector<int>{3, 4});
```
 
`toHaveLength(n)` — passes if `value.size() == n`.
 
```cpp
expect(std::vector<int>{1, 2, 3}).toHaveLength(3);
expect(std::string("hello")).toHaveLength(5);
expect(std::set<int>{}).toHaveLength(0);
```
 
`toBeEmpty()` — passes if `value.empty()`.
 
```cpp
expect(std::vector<int>{}).toBeEmpty();
expect(std::map<int,int>{}).toBeEmpty();
expect(std::string{}).toBeEmpty();
```
 
All container matchers support `.Not()`:
 
```cpp
expect(std::vector<int>{1, 2, 3}).Not().toContain(99);
expect(std::vector<int>{1, 2, 3}).Not().toBeEmpty();
expect(std::vector<int>{1, 2, 3}).Not().toHaveLength(1);
```

### Partial object

`toMatchObject(partial)` — passes if the actual object satisfies all field
constraints declared in the `PartialType<T>` builder. Fields not mentioned in
the matcher are ignored entirely.

Use `PartialType<T>::field(ptr, value)` to declare each constraint. The first
argument is a member pointer (`&T::field`), the second is the expected value.
The value must have the type of the field: for a `std::string` field, write
`std::string("alice")`, not `"alice"`, which does not compile.

```cpp
struct User {
    std::string name;
    int         age;
    std::string email;
};

User user{"alice", 30, "alice@example.com"};

// Only name and age are checked — email is ignored
cest::expect(user).toMatchObject(
    cest::PartialType<User>{}
        .field(&User::name, std::string("alice"))
        .field(&User::age, 30));

// Single field
cest::expect(user).toMatchObject(
    cest::PartialType<User>{}.field(&User::age, 30));

// Empty matcher — vacuously passes for any object
cest::expect(user).toMatchObject(cest::PartialType<User>{});
```

`.Not()` inverts the match — passes if **any** declared field fails to match:

```cpp
// Passes — age is 30, not 99
cest::expect(user).Not().toMatchObject(
    cest::PartialType<User>{}.field(&User::age, 99));

// Fails — all fields match, so .Not() throws
cest::expect(cest::Void([&] {
    cest::expect(user).Not().toMatchObject(
        cest::PartialType<User>{}.field(&User::age, 30));
})).toThrow();
```

On failure, the error message includes the matcher name, the expected value,
and the actual value of the mismatching field:

```
expect(<non-printable>).toMatchObject( expected: 99
 received: 30)
```

**Key semantics:**

- Comparison is **asymmetric**: the actual object may have more fields than
  the matcher declares — only declared fields are checked.
- Fields are checked in declaration order; the first failure short-circuits
  the rest.
- Each field is compared with `operator==`.
- Member pointers (`&T::field`) replace string names — no reflection required,
  everything is resolved at compile time.

### Exceptions

These matchers are available when `expect` receives a `cest::Void` (i.e. a
`std::function<void()>`).

`toThrow()` — passes if the callable throws any exception.

`toThrowType<E>()` — passes if the callable throws an exception of type `E`
(caught by `catch (const E &)`).

`toThrowMessage(expected)` — passes if the callable throws a `std::exception`
whose `what()` string equals `expected`. Accepts `std::string` or `const char *`
(the `const char *` overload is removed; string literals are implicitly converted
to `std::string`).

```cpp
expect(cest::Void([] { throw std::runtime_error("boom"); })).toThrow();

expect(cest::Void([] { throw std::runtime_error("err"); }))
    .toThrowType();

expect(cest::Void([] { throw std::runtime_error("exact message"); }))
    .toThrowMessage("exact message");
```

All three matchers support `.Not()`:

```cpp
expect(cest::Void([] {})).Not().toThrow();

expect(cest::Void([] { throw std::logic_error("other"); }))
    .Not().toThrowType();

expect(cest::Void([] { throw std::runtime_error("actual"); }))
    .Not().toThrowMessage("different");
```

> **Note:** `toThrowMessage` only catches `std::exception` and its subclasses.
> A callable that throws an unrelated type (e.g. a raw `int`) will not be
> caught and the matcher will fail.

### Readable failure diffs

`toBe`, `toEqual` and `toStrictEqual` explain *where* two values differ, so a
failure in a long string or a big container does not mean squinting at two walls
of text:

```
expect("the quick brown fox jumps over the lazy dog").toBe("the quick brown fox jumps ouer the lazy dog")
  first difference at index 27 (line 1, column 28)
  expected: "…ck brown fox jumps ouer the lazy dog"
  received: "…ck brown fox jumps over the lazy dog"
                                  ^
```

- **Strings** longer than 40 characters show a window around the first
  differing character with a caret under it; multi-line strings show the first
  differing line (`- expected` / `+ received`).
- **Vectors, maps and other containers** name the first mismatching position
  (`first mismatch at index 1, key "b": got {"b": 2}, expected {"b": 3}`) or the size
  difference.
- **Unordered containers** name an element that only one side has
  (`missing element: 4`, `unexpected element: 4`), or the key whose value
  differs.
- **Huge values** are cut after about 500 characters with a `… (N more)` marker
  (bytes for strings, elements for containers).

This only changes the message: what counts as equal is unchanged.

### Printing values

Failure messages, diffs, mock call lists and `it.each` names print values like this:

| Value | Printed as |
|---|---|
| `std::string`, `std::string_view`, `const char *` | `"abc"`, in quotes so that `"1"` and `1` differ, with `"`, `\` and control characters escaped |
| `char` | `'x'` |
| `bool` | `true` / `false` |
| Containers and maps | `[1, 2, 3]`, `[{"a": 1}]`, each element printed by these same rules |
| Your own type | see below |

For your own types, Cest looks for, in order:

1. a specialisation of `cest::Printer<T>`;
2. a `std::formatter<T>`, when the standard library has `<format>`;
3. an `operator<<`.

If none exists, the value prints as `<non-printable>`.

```cpp
struct Order { int Id; bool operator==(const Order &) const = default; };

template <> struct cest::Printer<Order> {
  static std::string print(const Order &o) { return "Order#" + std::to_string(o.Id); }
};

expect(Order{1}).toEqual(Order{2});   // expect(Order#1).toEqual(Order#2)
```

A `Printer` is the way to print a type in tests without giving it a global `operator<<`. Declare the specialisation before the first test that prints the type. It is also used for the elements of containers, the arguments of mock calls (`[2 call(s): (Order#1), (Order#2)]`) and `it.each` names. In names, strings and chars are written without quotes: `"{0} backend"` gives `sqlite backend`.

### Where an assertion failed

Every failure ends with the file and line of the `expect()` that failed, in the
console output, the summary and the JUnit report:

```
  ✗ adds two numbers (<1 ms)
    expect(3).toBe(4)
    at /home/me/project/tests/test_math.cpp:12
```

This works for every kind of expectation (built-in and custom matchers, mocks,
call orders, `toThrow`) and in hooks. It needs `std::source_location`, which
every supported compiler has except older libc++ versions; there, the line is
left out.

A helper that checks values for its caller can make failures point at the
caller instead: take a `std::source_location` defaulted to `current()`, and
pass it to `expect()` as a second argument.

```cpp
void expectValidUser(const User &user,
                     std::source_location where = std::source_location::current()) {
  cest::expect(user.Name.empty(), where).toBe(false);
  cest::expect(user.Age, where).toBeGreaterThan(0);
}
```

### Negation

`.Not()` — inverts the sense of any matcher. C++ does not allow `not` as an unqualified identifier in every context, hence the capitalised form.

```cpp
expect(1).Not().toBe(2);
expect(0.0).Not().toBeNaN();
expect(value).Not().toBeInfinite();
```

### Soft assertions

`expect()` stops the test at its first failure. When a test checks several independent things (the fields of a parsed record, the cells of a table), use a soft expectation: its failure is recorded, the test goes on, and fails at its end with every recorded failure. This is GoogleTest's `EXPECT_*` next to `ASSERT_*`, or Catch2's `CHECK` next to `REQUIRE`.

```cpp
it("parses every field", [] {
  const auto r = parse(line);
  cest::softExpect(r.name).toBe("Ada");
  cest::softExpect(r.age).toBe(36);
  cest::softExpect(r.city).toBe("London");
});

it("checks a table", [] {
  cest::soft([&] {             // every expect() inside is soft, helpers too
    for (const auto &row : table)
      checkRow(row);
  });
});
```

```
● parser > parses every field
  2 assertions failed
  1) expect(37).toBe(36)
     at tests/test_parser.cpp:4
  2) expect("Paris").toBe("London")
     at tests/test_parser.cpp:5
```

- **Every expectation can be soft:** the built-in matchers, custom matchers, mocks, call order, exceptions, death tests and snapshots. `.Not()` keeps it soft.
- **A hard failure still stops the test.** It is listed after the soft failures recorded before it.
- **Hooks:** soft failures of `beforeEach` and `afterEach` belong to their test. Soft expectations are meant for tests and those hooks.
- **Threads:** recorded per thread. A soft expectation on another thread is not seen by the test.
- **Other modes:** the failures reach the console, JUnit, `--isolate` and `-j` like any failure.

### Context messages

When an assertion fails inside a loop, a helper or an `it.each` row, add the context it needs: `cest::Info` and `CEST_CAPTURE` add messages to every failure of their scope. They are GoogleTest's `SCOPED_TRACE`, or Catch2's `INFO` and `CAPTURE`.

```cpp
for (std::size_t i = 0; i < values.size(); ++i) {
  cest::Info context("index ", i);   // strings as they are, other values printed
  CEST_CAPTURE(values[i]);           // "values[i] := -3"
  expect(values[i] > 0).toBe(true);
}
```

```
● checks every value
  expect(false).toBe(true)
    info: index 2
    info: values[i] := -3
  at tests/test_values.cpp:16
```

- **Scope:** a message lasts from its declaration to the end of its scope. Nested scopes are shown outermost first, and messages of ended scopes are not shown.
- **Values:** they are printed as in failure messages (see "Printing values"). `CEST_CAPTURE(a, b)` names each argument by its source text.
- **Exceptions:** when a test ends with an exception rather than an assertion, the messages of the scopes the exception left are shown under `threw: ...`.
- **Soft assertions:** each soft failure keeps the messages open when it was recorded.
- **Threads:** messages are per thread.

## Parameterized tests

`it.each` registers one test per row of a table, and `describe.each` one `describe` block per row. Each row is a test of its own: it has its own path and its own pass or failure, and works with filtering, focus, random order and `--failed-first`. A failing row does not stop the others.

```cpp
using Row = std::tuple<int, int, int>;

it.each<Row>({{1, 1, 2}, {2, 3, 5}, {-1, 1, 0}})
    ("adds {0} + {1} = {2}", [](int a, int b, int sum) {
      expect(a + b).toBe(sum);
    });

describe.each<std::string>({"sqlite", "postgres"})
    ("{0} backend", [](const std::string &backend) {
      it("connects", [backend] { /* ... */ });
    });
```

```
  ✓ adds 1 + 1 = 2
  ✓ adds 2 + 3 = 5
  ✓ adds -1 + 1 = 0
  sqlite backend
    ✓ connects
  postgres backend
    ✓ connects
```

- **Rows.** A `std::tuple` or `std::pair` row is unpacked into the parameters of the callable. The callable can also take the whole tuple. Any other row type (`int`, `std::string`, a struct) is passed as is.
- **Names.** `{0}`, `{1}`, ... are replaced by the elements of the row, printed like values in failure messages. A row that is not a tuple is element `{0}`. A placeholder past the end of the row is left as written.
- **Lifetime.** Rows and the callable are copied into each test, so they must be copyable.
- **Duplicate names.** Give each row a different name, usually by using its values. Two tests with the same name in the same `describe` both run, but `--filter`, `--exact` and the failure cache cannot tell them apart. Cest prints a warning when that happens, for `it.each` rows and plain `it` alike.
- `.skip` and `.only` are not available on `it.each` yet. Wrap the table in a `describe.skip` or `describe.only` instead.

### Typed tests

`it.each` takes values. To run the same test for several **types**, as with GoogleTest's `TYPED_TEST` or Catch2's `TEMPLATE_TEST_CASE`, give the types to `forTypes` and write the test as a template lambda:

```cpp
it.forTypes<int, long, double>("adds zero", []<typename T>() {
  expect(add(T{1}, T{0})).toBe(T{1});
});

describe.forTypes<std::vector<int>, std::deque<int>>("container", []<typename C>() {
  it("starts empty", [] { expect(C{}.size()).toBe(0u); });
});

using Numbers = std::tuple<int, float>;
it.forTypes<Numbers>("halves", []<typename T>() { /* ... */ });   // a tuple gives its types
```

- **Names:** one test (or `describe`) per type, named with it: `adds zero <int>`, `container <std::vector<int>>.starts empty`. A failure therefore names the type.
- **Readable names:** type names come from the compiler, without the `class ` / `struct ` that MSVC adds. Specialise `cest::TypeName` for a shorter one. The argument matchers (`any<T>()`) use it too:

  ```cpp
  template <> struct cest::TypeName<Matrix<float, 4>> {
    static std::string name() { return "Matrix4f"; }
  };
  ```

- **Ordinary tests:** the tests registered are like any other. `--filter`, `--list-tests`, `--shard`, `-j` and tags all apply, and `it.forTypes` takes the same options as `it` (`{.Timeout = 500ms}`).

### Property-based tests

An example-based test checks the inputs you thought of. `cest::forAll` checks a property on many generated inputs (100 by default) and, when one fails, **shrinks** it to a minimal counterexample, as QuickCheck and RapidCheck do:

```cpp
it("reverse twice is identity", [] {
  cest::forAll([](const std::vector<int> &v) {   // one generated value per parameter
    auto r = v;
    std::reverse(r.begin(), r.end());
    std::reverse(r.begin(), r.end());
    expect(r).toEqual(v);
  });
});

it("parses what it formats", [] {
  cest::forAll(cest::gen::inRange(1, 100), cest::gen::string(),   // explicit generators
               [](int n, const std::string &s) { /* ... */ });
});
```

A failure shows the counterexample, the seed and the failure of that input:

```text
property failed after 4 case(s), shrunk 7 time(s)
  counterexample: (50)
  seed: 1234 (rerun with --seed=1234)
  expect(50).toBeLessThan(50)
```

- **Reproducing:** the inputs come from the run's seed, the test's path and the number of the `forAll` call in the test, so `--seed=<n>` regenerates them, whatever the test order. `--isolate` children and `-j` workers use the parent's seed.
- **How many cases:** `--property-cases=<n>` for the whole run, or per call with options passed first: `cest::forAll(cest::PropertyOptions{.Cases = 500, .MaxShrinks = 1000, .Seed = 42}, ...)`. `Seed` fixes this call's inputs whatever the run's seed. The first case is the smallest (empty containers, small numbers), and the values grow with the case number.
- **Inside a property** use `expect` as usual; an exception also fails it. `CEST_CAPTURE` and `cest::Info` messages of the failing case are kept. Inside `cest::soft`, a failing property records one soft failure, with its counterexample.

**Generators** (namespace `cest::gen`). Every generator shrinks, and so do the ones built from it:

| Generator | Values | Shrinks toward |
|---|---|---|
| `arbitrary<T>()` | integers, floating point, `bool`, `char`, `std::string`, `std::vector`, `std::optional`, `std::pair`, `std::tuple`, and your types (see below). `forAll(fn)` uses it for each parameter | 0, `false`, `'a'`, shorter containers, `nullopt` |
| `inRange(low, high)` | integers in `[low, high]` | the value closest to 0 |
| `realInRange(low, high)` | floating point in `[low, high)` | 0 and integers in the range |
| `character()`, `string(chars = character())` | printable ASCII | `'a'`, `""` |
| `vectorOf(g)`, `containerOf<C>(g)` | 0 to `size` elements of `g` (`C`: `std::vector`, `std::deque`, `std::list`, `std::set`, ...) | fewer elements, then simpler ones |
| `optional(g)` | `std::nullopt` one time in five | `std::nullopt` |
| `tuple(g...)`, `build<T>(g...)` | `std::tuple`, or `T{a, b, ...}` for a struct | each field |
| `elements({a, b, c})`, `oneOf(g1, g2, ...)` | one of the values, or of the generators | the first value |
| `just(v)` | always `v` | (does not shrink) |
| `g.map(f)`, `map(g, f)` | `f(x)` | through `x` |
| `g.filter(pred)`, `filter(g, pred)` | the values of `g` that satisfy `pred` (100 tries per value, then an error) | the simpler values that still satisfy `pred` |

Shrinking through `filter` looks past the values the filter rejects: when a simpler value is rejected, the values it shrinks to are tried in its place, up to 3 rejected values in a row. A filter that rejects most values still slows generation down (100 tries per case at most), so generate such values directly when you can (`inRange(0, 50).map([](int x) { return 2 * x + 1; })` for odd numbers).

**Your types.** Specialise `cest::Arbitrary<T>` so that `forAll` can generate `T` parameters; `build` gives the struct shrinking field by field. A printer (`operator<<`, `std::formatter` or `cest::Printer`) shows it in the counterexample:

```cpp
struct Point { int X, Y; };

template <> struct cest::Arbitrary<Point> {
  static cest::gen::Gen<Point> make() {
    return cest::gen::build<Point>(cest::gen::inRange(-100, 100),
                                   cest::gen::inRange(-100, 100));
  }
};

cest::forAll([](Point p) { expect(distance(p, p)).toBe(0); });
```

A generator from scratch is a `cest::gen::Gen<T>` built from a function of a `cest::gen::Random &` and the case's `size`, returning a `cest::gen::Shrinkable<T>`: a value with a function that lists its simpler values. Building on the generators above is usually enough.

## Skipping tests and suites

Both `it` and `describe` support a `.skip()` call that marks a test or an entire suite as skipped. Skipped items appear in yellow in the output and are counted separately — they do not affect the pass/fail result.

### `it.skip` — skip a single test

```cpp
describe("my suite", [] {
    it("this runs", [] { expect(1).toBe(1); });

    it.skip("this is skipped — body never executes", [] {
        expect(false).toBeTruthy(); // never reached
    });

    it("this also runs", [] { expect(2).toBe(2); });
});
```

Rules that `cest` enforces for skipped tests, matching Jest:

- The test body is **never called**.
- `beforeEach` / `afterEach` hooks are **not called** for the skipped test.
- `beforeAll` / `afterAll` are unaffected — they still fire once for the suite.
- Non-skipped siblings run normally.

### `describe.skip` — skip an entire suite

```cpp
describe.skip("whole suite is skipped", [] {
    it("will not run", [] { /* ... */ });

    describe("nested inside skipped — also skipped", [] {
        it("will not run either", [] { /* ... */ });
    });
});
```

Rules:

- All tests directly inside the skipped suite are skipped.
- All **nested** `describe` blocks inside the skipped suite are also skipped, recursively.
- Sibling `describe` blocks at the same level are **not** affected.

## Planned tests and known bugs

### `it.todo` — a test still to write

```cpp
it.todo("handles leap years");
```

A todo test has no body and never runs. It is listed as `✎ todo handles leap years`, and counted apart from the skipped tests: `Tests: 2 todo, 3 passed, 5 total`. It never changes the exit code. The JUnit report gives it `<skipped message="todo"/>`, `--summary-only` adds `TODO 2`, and `--list-tests=json` marks it `"todo": true`. It stays a todo inside a `describe.skip`.

### `it.failing` — a test expected to fail

```cpp
it.failing("rounds half to even", [] {   // known bug #123
  expect(roundHalfEven(2.5)).toBe(2.0);
});
```

- **Inverted result:** the test passes when its body fails (a hard or soft assertion, or an exception), and fails when its body passes, with `this test was expected to fail, but it passed; remove `.failing``. The run then tells you the bug is fixed.
- **What still fails it:** a failing `beforeEach` / `afterEach` hook counts as the body failing. A crash or a timeout fails the test, as for any test.
- **Options:** it takes the same options as `it`, like `{.Timeout = 500ms}`. `--list-tests=json` marks it `"failing": true`.

## Focusing tests and suites

Both `it` and `describe` support a `.only()` call that activates **focus mode**. When focus mode is active, only focused items run — everything else is silently skipped. A yellow banner is printed at the start of the run to remind you that focus mode is on.

> **Warning:** focus mode is a development tool. Never commit `.only()` calls — they will silently suppress most of your test suite in CI.

### `it.only` — focus a single test

```cpp
describe("my suite", [] {
    it("this is skipped in focus mode", [] { /* ... */ });

    it.only("only this test runs", [] {
        expect(6 * 7).toBe(42);
    });

    it("this is also skipped in focus mode", [] { /* ... */ });
});
```

### `describe.only` — focus an entire suite

```cpp
describe.only("only this suite runs", [] {
    it("runs", [] { expect(1).toBe(1); });
    it("also runs", [] { expect(2).toBe(2); });
});

describe("this whole suite is skipped in focus mode", [] {
    it("will not run", [] { /* ... */ });
});
```

### Mixing `it.only` and `describe.only`

Focus mode is global: as soon as any `.only()` appears anywhere in the binary, every non-focused item is suppressed. You can mix `it.only` and `describe.only` freely — all focused items run, everything else does not.

```cpp
describe("suite A", [] {
    it.only("focused test in A — runs", [] { expect(true).toBeTruthy(); });
    it("non-focused test in A — skipped", [] { /* ... */ });
});

describe.only("suite B — all tests run", [] {
    it("runs", [] { expect(42).toBe(42); });
});
```

### Rules that `cest` enforces for focus mode, matching Jest

- A focused test inside a non-focused suite still runs — focus propagates upward.
- A non-focused test inside a focused suite runs — the suite focus covers all its children.
- `beforeEach` / `afterEach` / `beforeAll` / `afterAll` hooks fire normally for tests that run under focus mode.
- Tests and suites marked with `.skip()` inside a focused suite remain skipped.
- The runner exits with code `0` if all focused tests pass, `1` if any fail — same as normal mode.

### Testing focused behaviour in isolation

Because `.only()` is global, tests for focus mode must live in a **separate binary** compiled from their own `TEST_SUITE` file. This prevents focus mode from suppressing the rest of your test suite:

```cmake
add_executable(test_focus test_focus.cpp)
target_include_directories(test_focus PRIVATE include)
add_test(NAME focus_mode COMMAND test_focus)
```

## Lifecycle hooks

All four Jest hooks are supported with the usual semantics:

```cpp
describe("my suite", [] {
    beforeAll([]  { /* once, before the first test in this suite */ });
    afterAll([]   { /* once, after the last test in this suite   */ });
    beforeEach([] { /* before every test in this suite           */ });
    afterEach([]  { /* after every test in this suite            */ });

    it("test 1", [] { /* ... */ });
    it("test 2", [] { /* ... */ });

    describe("nested", [] {
        beforeEach([] { /* runs AFTER the outer beforeEach */ });
        afterEach([]  { /* runs BEFORE the outer afterEach */ });
        it("nested test", [] { /* ... */ });
    });
});
```

Rules that `cest` enforces, matching Jest:

- **`beforeAll` / `afterAll`** fire exactly once per suite, wrapping all of that suite's tests and its children's tests.
- **`beforeEach`** chains run **outermost-first**: the parent suite's `beforeEach` runs before the child suite's `beforeEach` before each test.
- **`afterEach`** chains run **innermost-first**: the child's `afterEach` runs before the parent's, after each test.
- **`afterEach` always runs**, even if the test or a `beforeEach` threw — so cleanup is reliable.
- A throwing hook is reported inline and marks the affected test as failed.

### Fixtures

`fixture<T>` is sugar for the "build a fresh object in `beforeEach`, tear it
down in `afterEach`" pattern. It registers both hooks for you and hands back a
handle that behaves like a pointer to the current test's instance:

```cpp
describe("Database", [] {
    auto db = fixture<Database>([] { return Database::temp(); },
                                [](Database &d) { d.close(); }); // optional

    it("stores a row", [db] {
        db->insert({1, "hello"});
        expect(db->count()).toBe(1);
    });

    it("starts empty again", [db] { expect(db->count()).toBe(0); });
});
```

- The factory runs before **every** test, so tests never see each other's state.
  `T` does not need to be movable.
- The optional teardown runs after every test, including failed ones, before the
  instance is destroyed.
- Capture the fixture **by value** (`[db]` or `[=]`): the `describe` body has
  returned by the time tests run, so `[&]` would dangle. A copy is a cheap
  handle onto the same instance.
- Using it outside a test (for instance in `beforeAll`) throws a clear error.
- Fixtures nest: an inner `describe` can use its parent's fixture and add its own.

## Global setup and teardown

`beforeAll` and `afterAll` belong to a describe. For work done once for the whole test binary (start a server, create a temporary database, initialise a library), register global hooks at namespace scope, as with Jest's `globalSetup` / `globalTeardown` or GoogleTest's `::testing::Environment`:

```cpp
CEST_GLOBAL_SETUP([] { gServer = startServer(); });
CEST_GLOBAL_TEARDOWN([] { gServer.stop(); });

// Or state shared by every test, with its own setUp / tearDown:
struct Database : cest::GlobalFixture {
  Connection Db;
  void setUp() override { Db = connect(":memory:"); }
  void tearDown() override { Db.close(); }
};
CEST_GLOBAL_FIXTURE(Database);

it("reads a row", [] {
  auto &db = cest::globalFixture<Database>().Db;   // the set-up instance
  // ...
});
```

- **Order:** the setups run in registration order, before the first `beforeAll` or test; the teardowns run after the last test and `afterAll`, in reverse order. A `CEST_GLOBAL_FIXTURE` constructs its object, then calls `setUp`; it calls `tearDown`, then destroys the object. Across source files, the registration order is the order in which C++ initialises them, which the language leaves unspecified: keep hooks that depend on each other in one file.
- **A setup that throws** fails the run (exit code 3): it prints `cest: global setup at file.cpp:12 failed: <message>` and `cest: no test was run`. The teardowns of the hooks set up before it still run; the others do not.
- **Teardowns** run even when tests failed or `--bail` stopped the run. A teardown that throws is reported the same way and gives exit code 3 when no test failed.
- **When they run:** only when a test runs. `--list-tests`, a filter that selects no test, and an empty shard run no global hook. With `--repeat`, they run once per run. `cest::globalFixture<T>()` throws `std::logic_error` outside that window.

**With `--isolate` and `-j`, global hooks run once per process that runs tests, as `beforeAll` does.** The parent process only starts the children and reports, so it runs no hook. With `-j <n>`, each of the `n` workers runs the setups before its first test and the teardowns after its last one. With `--isolate`, every test's child runs them, so a slow setup is paid once per test. State cannot be shared between processes this way: when the children need one server, start it outside the tests (a CTest fixture, a script) and pass its address in the environment.

## Benchmarks

Quick measurements can live next to the tests, as with Catch2's `BENCHMARK`. `cest::bench` measures only the part given to `state.measure()`. The code around it is setup and runs once per sample, untimed:

```cpp
it("sorts quickly", [] {
  std::vector<int> data = randomData(10'000);
  cest::bench("std::sort 10k", [&](cest::BenchState &state) {
    auto copy = data;                                    // setup, not measured
    state.measure([&] { std::sort(copy.begin(), copy.end()); });
  });
});
```

```
my_tests --benchmark               # measure (benchmarks are skipped otherwise)
my_tests --benchmark-samples=20    # 20 samples instead of 100; implies --benchmark
```

```text
Benchmarks:
  bench std::sort 10k   mean 412.3 µs   σ 8.1 µs   min 401.0 µs   median 410.2 µs   (100 samples × 1 iteration)
```

- **Skipped by default:** without `--benchmark`, the function is not called, so a normal run stays fast. The summary lists the skipped benchmarks with their test.
- **How it measures:**
  - it first raises the iterations per sample until a sample lasts at least 1 ms, then warms up for at least 10 ms;
  - then it takes the samples (100 by default);
  - the times are per iteration: mean, sample standard deviation (σ), minimum and median.
- **`cest::doNotOptimize(value)`** makes the compiler treat `value` as used, so the work computing it is not removed. The value a `measure` lambda returns gets the same treatment.
- **The result:** `cest::bench` returns it as a `cest::utils::BenchmarkResult` (times in nanoseconds), for assertions such as an upper bound.
- **Reporters** receive every result through `onBenchmark`. The JSON reporter writes a `"benchmarks"` array that tools can compare between runs:

  ```json
  {"name": "std::sort 10k", "test": "sorting.sorts quickly", "skipped": false, "samples": 100, "iterations": 1, "meanNs": 412300.000, "stdDevNs": 8100.000, "minNs": 401000.000, "medianNs": 410200.000}
  ```
- **With `--isolate` and `-j`,** each benchmark runs in its child process or worker, and the parent reports it.

There is no comparison with a baseline. For stable numbers, build in Release and keep the machine quiet; the benchmarks run in the test's thread, with its hooks.

## Leak detection

A test that leaks memory passes unless a sanitizer build runs. As in CppUTest, Cest can count the allocations of each test and fail the ones that do not free them:

```cpp
#define CEST_MAIN
#define CEST_LEAK_DETECTION   // in one source file of the test binary, like CEST_MAIN
#include <cest.hpp>
```

```
my_tests --detect-leaks
```

```text
✗ parser.keeps no state (3 ms)
  leaked 2 allocations, 96 bytes, during the test
```

```cpp
it("frees its buffers", fn, {.DetectLeaks = true});    // checked even without --detect-leaks
it("caches on purpose", fn, {.DetectLeaks = false});   // never checked
```

- **How it counts:** `CEST_LEAK_DETECTION` replaces the global `operator new` and `operator delete`, all forms (array, aligned, nothrow, sized). A test is charged for the blocks allocated during its `beforeEach`, body and `afterEach` and not freed by the end of its `afterEach`. Memory allocated before the test and freed in it does not hide a leak. The summary gives counts and bytes, not where the blocks were allocated.
- **Off by default, free when off:** without `CEST_LEAK_DETECTION`, nothing is replaced. With it but without `--detect-leaks`, each allocation still carries a small header, and only tests with `{.DetectLeaks = true}` are checked. `--detect-leaks` without `CEST_LEAK_DETECTION` prints a warning and checks nothing.
- **A failing test** is reported with its failure, not with a leak: its failure message itself is allocated during the test.
- **With `--isolate` and `-j`,** each child or worker checks its own tests.

**Caveats:**

- **Other threads:** the count is global. A background thread (a logger, a thread pool started by the test) that allocates while a test runs and frees later makes that test look leaky. Join your threads before the test ends, or opt the test out.
- **First-use caches:** a function-local `static`, a lazily built singleton or a stream buffer created during the test stays allocated, and counts as a leak in the first test that triggers it. Initialise it in a global setup (see "Global setup and teardown") or opt the test out.
- **Sanitizers:** AddressSanitizer, ThreadSanitizer and MemorySanitizer replace `operator new` themselves, so `CEST_LEAK_DETECTION` does nothing in those builds, and `--detect-leaks` says so. AddressSanitizer's own LeakSanitizer reports leaks there, at exit.
- **Memory crossing DLLs:** on Windows, a block allocated by a DLL with its own `operator new` and freed by the test binary (or the reverse) does not go through the same functions. Keep allocation and deallocation in the same module, as Windows already requires.

## Mocking
 
There are three paths — they solve different problems and trade portability for power.
 
### Tier A: `MockFn<Sig>` via dependency injection (fully portable)
 
No inheritance, no vtable, zero-cost in production. Parameterize your code by a dependency type and inject a `MockFn` in tests.
 
```cpp
template <typename Sender>
class Notifier {
    Sender Value;
public:
    explicit Notifier(Sender sender) : Value(std::move(sender)) {}
    void notify(std::string user, std::string msg) { Value(user, msg); }
};
 
// In a test:
MockFn<void(std::string, std::string)> sender;
Notifier<decltype(sender)> n(sender);
n.notify("alice", "hi");
 
expect(sender).toHaveBeenCalledTimes(1);
expect(sender).toHaveBeenCalledWith(std::string("alice"), std::string("hi"));
```
 
Jest-style API available: `mockReturnValue`, `mockReturnValueOnce`, `mockImplementation`, `mockImplementationOnce`, `mockThrow`, `mockThrowOnce` (see [Implementations and results](#implementations-and-results)), `mockClear`, `mockReset`, `calls()`, `callCount()`. Matchers: `toHaveBeenCalled`, `toHaveBeenCalledTimes`, `toHaveBeenCalledWith`, `toHaveBeenLastCalledWith`, `toHaveBeenNthCalledWith` (see [Checking one call](#checking-one-call)). All three `...CalledWith` matchers accept [argument matchers](#argument-matchers). Mock copies share the call history (internal `shared_ptr`), so passing the mock by value to your system-under-test works as expected.
 
This tier ships in the `Cest::Cest` (core) target — no extra link required.
 
#### Checking one call

`toHaveBeenCalledWith` passes if any call matches. To check one call, use `toHaveBeenLastCalledWith` or `toHaveBeenNthCalledWith`, which counts from 1 like Jest:

```cpp
save("draft-1");
save("draft-2");
save("draft-3");

expect(save).toHaveBeenLastCalledWith("draft-3");
expect(save).toHaveBeenNthCalledWith(1, "draft-1");
expect(save).Not().toHaveBeenNthCalledWith(2, "draft-1");
```

A mock with fewer than `n` calls fails `toHaveBeenNthCalledWith(n, ...)` (`received: only 1 call(s)`) and passes its `.Not()` form. A mock that was never called fails `toHaveBeenLastCalledWith` in the same way (`received: no calls`).

#### Implementations and results

What a call does is decided in this order:

1. **The `...Once` entries**, in the order they were added: `mockImplementationOnce(fn)`, `mockReturnValueOnce(value)` and `mockThrowOnce(error)` each serve one call.
2. **The implementation:** the last of `mockImplementation(fn)`, `mockReturnValue(value)` and `mockThrow(error)`. As in Jest, `mockReturnValue` replaces an implementation set before it.
3. **Otherwise** the mock returns `R{}`. A strict mock fails the test instead (see below).

```cpp
MockFn<int(int)> fetch;
fetch.mockReturnValue(0)
    .mockImplementationOnce([](int id) { return id * 2; })
    .mockThrowOnce(std::runtime_error("timeout"));

fetch(4);                      // 8
fetch(4);                      // throws std::runtime_error("timeout")
fetch(4);                      // 0
```

Each call's outcome is recorded next to its arguments: `results()` gives, per call, whether it returned (`Returned`) and a copy of the value (`Value`, when the return type can be copied). A call that threw did not return. The return matchers use them:

```cpp
expect(fetch).toHaveReturned();                  // at least one call returned
expect(fetch).toHaveReturnedTimes(2);            // calls that threw do not count
expect(fetch).toHaveReturnedWith(8);             // a value, or an argument matcher
expect(fetch).toHaveLastReturnedWith(cest::that<int>([](int v) { return v >= 0; }));
expect(fetch).Not().toHaveReturnedWith(-1);
```

A failure lists what each call gave back, for example `received: [3 result(s): 8, threw, 0]`. `mockClear` forgets the results with the calls; `mockReset` also drops the implementation and the `...Once` entries.

**Strict mocks**, like gmock's `StrictMock`, fail the running test on a call that nothing was configured for:

```cpp
auto charge = MockFn<bool(int)>::strict("charge");
charge.mockReturnValueOnce(true);
charge(10);                    // true
charge(20);                    // fails: unexpected call (20) of strict mock charge: it has
                               // no implementation, return value or once entry
```

The call is still recorded. Inside `cest::soft` or with soft expectations, the failure is soft and the mock returns `R{}`.

#### Recorded arguments

The implementation receives the arguments of the caller, as the real function would. The recorded calls are copies, made before it runs:

```cpp
MockFn<void(int&)> increment;
increment.mockImplementation([](int& n) { ++n; });

int count = 1;
increment(count);                            // count is now 2
expect(increment).toHaveBeenCalledWith(1);   // the value when it was called
```

- **A derived object passed as a `const Base&` is recorded as a `Base`:** only the copy is sliced, the implementation sees the whole object. To check a derived member, do it in the implementation.
- **Every argument type must be copyable.** Calling a mock that takes a `std::unique_ptr` or a reference to an abstract class does not compile.

#### Argument matchers

When only some arguments matter, or only a property of one, use an argument matcher in that position of `toHaveBeenCalledWith`. The other arguments are still compared with `==`.

```cpp
expect(sendEmail).toHaveBeenCalledWith(
    cest::any<std::string>(),                       // any recipient
    cest::that<std::string>([](const std::string &body) {
      return body.find("invoice") != std::string::npos;
    }, "mentions an invoice"));

expect(log).toHaveBeenCalledWith(cest::anything(), 42);
```

| Matcher | Matches |
|---|---|
| `cest::anything()` | any argument |
| `cest::any<T>()` | any argument of type `T`. The type is checked at compile time: the mock's argument must convert to `T`. |
| `cest::that<T>(predicate[, description])` | the arguments for which `predicate(const T &)` returns true |

They work with `.Not()` and with spies. A failure names them by their description, followed by the calls the mock received:

```
expect(mock).toHaveBeenCalledWith(any<std::string>, that(mentions an invoice))
  received: [1 call(s): ("bob", "see you tomorrow")]
```

#### Spying on an existing callable

`spy(callable)` wraps a lambda, a `std::function` or a function pointer in a
`MockFn` that **forwards every call to the original and records it**, like
Jest's `jest.spyOn`. You get the whole `MockFn` API (`callCount()`, `calls()`,
`toHaveBeenCalledWith`, ...) without reimplementing the behaviour:

```cpp
auto real = [](int a, int b) { return a + b; };
auto spied = spy(real);

spied(1, 2);                              // returns 3, and is recorded
expect(spied).toHaveBeenCalledWith(1, 2);
expect(spied.callCount()).toBe(std::size_t(1));
```

`mockClear()` forgets the calls but keeps forwarding; `mockImplementation(...)`
replaces the original; `mockReset()` removes it. The original receives the
arguments of the caller, so a parameter it takes by reference can be changed (see
[Recorded arguments](#recorded-arguments)).

#### Asserting call order across mocks

Give mocks a shared `CallOrder` and assert that they ran in a given sequence.
`toHaveCalledInOrder` checks a *subsequence*: other calls may happen in
between, only the relative order of the mocks you list matters. Listing a mock
twice expects it to have been called twice.

```cpp
CallOrder order;
MockFn<void(std::string)> chargeCard{order, "chargeCard"};   // name is optional
MockFn<void(std::string)> sendReceipt{order, "sendReceipt"};
MockFn<void(std::string)> logAudit{order, "logAudit"};

checkout(chargeCard, sendReceipt, logAudit);  // code under test

expect(order).toHaveCalledInOrder(chargeCard, sendReceipt);
expect(order).toHaveCalledInOrder(chargeCard, logAudit);
expect(order).Not().toHaveCalledInOrder(logAudit, chargeCard);
```

A failure prints the recorded sequence:

```
expect(callOrder).toHaveCalledInOrder(sendReceipt, chargeCard)
  recorded calls: chargeCard, sendReceipt, logAudit
  stopped matching at: chargeCard
```

`spy(order, callable)` creates a spy that takes part in the ordering. Mocks that
were not constructed with the `CallOrder` are simply not recorded.

### Tier B: `hotpatch()` — runtime interception
 
For cases where you **cannot** modify the calling code: free functions from a third-party library, existing non-virtual methods that you do not want to templatize. Rewrites the first instructions of the target function with a jump to your replacement, and restores on guard destruction.
 
Supported on Linux and Windows, on x86_64 and ARM64. **Not on macOS:** the system does not let a program make its own code writable (W^X on the `__TEXT` segment), so `hotpatch()` fails there. On macOS, use `MockFn` (Tier A) or [`VTableGuard`](#virtual-methods-vtableguard) for virtual methods.
 
```cpp
int real_multiply(int a, int b) { return a * b; }
int fake_multiply(int, int) { return 999; }
 
{
    auto guard = hotpatch(&real_multiply, &fake_multiply);
    real_multiply(6, 7);  // -> 999
}
real_multiply(6, 7);      // -> 42 (restored)
```

Store the guard: without a variable, it is destroyed at the end of the statement and the patch is removed at once. The compiler warns about it.
 
Hot-patching has hard requirements that conflict with several modern compiler defaults (Control Flow Guard, Incremental Linking, function inlining). To keep the user from having to discover and apply each flag manually, the library exposes two CMake facets: `Cest::Mock` and `Cest::MockStrict`.
 
#### `Cest::Mock` — recommended default
 
Link `Cest::Mock` and you get hot-patching that just works. No annotations on your functions are required.
 
```cmake
find_package(Cest REQUIRED)
add_executable(my_tests test_main.cpp)
target_link_libraries(my_tests PRIVATE Cest::Mock)
```
 
Linking `Cest::Mock` propagates these flags to the consumer:
 
- `/guard:cf-` and `/GUARD:NO` (MSVC) — disable Control Flow Guard.
- `/INCREMENTAL:NO` (MSVC) — disable incremental linking, which would otherwise place a thunk before each function and break the patch.
- `/Ob0` (MSVC) or `-fno-inline -fno-inline-functions` (GCC/Clang) — disable inlining globally so that any function can be hot-patched without explicit annotation.
 
Trade-off: the test binary loses inlining, so it's a less optimized build than production. For a unit-test binary this is almost always acceptable.
 
> **Note (MSVC):** when `STRICT_MODE` is on, MSVC will emit warning D9025 ("overriding `/guard:cf` with `/guard:cf-`") at compile time. This is intentional — Control Flow Guard must be disabled for hot-patching to work. The warning is cosmetic and does not fail the build. `D9025` is a command-line driver warning and cannot be suppressed via `/wd9025`.
 
#### `Cest::MockStrict` — fine-grained control
 
Link `Cest::MockStrict` if you want to keep inlining enabled in your test binary (e.g. for performance-sensitive integration tests). In exchange, **every function you intend to hot-patch must be annotated** with `CEST_MOCKABLE` (which expands to `__declspec(noinline)` on MSVC and `__attribute__((noinline))` elsewhere).
 
```cpp
#include <cest/macros/attributes.hpp>
 
CEST_MOCKABLE int real_multiply(int a, int b) { return a * b; }
 
// In test:
auto guard = hotpatch(&real_multiply, &fake_multiply);
```
 
`Cest::MockStrict` propagates the same Control Flow Guard and incremental linking flags as `Cest::Mock`, but does **not** disable inlining globally.
 
#### `hotpatchMethod()` — non-virtual member functions
 
For non-virtual methods, use the `hotpatchMethod` overload. The replacement is a free function whose first parameter is the class pointer (the implicit `this`):
 
```cpp
struct Calculator {
    int compute(int x) { return x * 10; }
};
 
int mockCompute(Calculator*, int) { return -1; }
 
Calculator c;
auto guard = hotpatchMethod(&Calculator::compute, &mockCompute);
c.compute(5);  // -> -1
```
 
A const-qualified overload is provided for `const` methods. The replacement's first parameter must then be `const Class*`.
 
#### Caveats to know about
 
- **Affects all instances.** `hotpatchMethod` patches the function code, which is shared across all instances of the class. To replace a virtual method of one instance, use [`VTableGuard`](#virtual-methods-vtableguard).
- **Not for virtual methods.** Use `hotpatchMethod` only for non-virtual methods. Virtual dispatch goes through the vtable, which `hotpatch` does not touch: use `VTableGuard` for those.
- **Multiple/virtual inheritance under MSVC.** `hotpatchMethod` extracts the function address from a member pointer via `memcpy`. Under MSVC, this is reliable only for single-inheritance classes. Classes with multiple or virtual inheritance use a larger member-pointer representation.
- **Not thread-safe during the patch itself.** Apply patches in single-threaded test setup, not concurrently.
- **No "call original" from the replacement.** This is replace-and-restore, not a full detour trampoline.
- **Build configuration:** linking `Cest::Cest` only adds the C++20 requirement and the include path to your targets. Cest's own strict settings (`CommonConfig`: warnings as errors, `UNICODE`, `/guard:cf`, ...) reach your code only if you configure Cest with `-DSTRICT_MODE=ON`.
 
### Virtual methods: `VTableGuard`

`VTableGuard` replaces a virtual method by editing virtual tables, not code. That makes it the right granularity for virtual methods: one instance can be changed and its siblings left alone. It needs none of the hot-patching build flags, works on Linux, macOS and Windows in every build configuration, and ships in `Cest::Mock` (`#include <mocks.hpp>`).

```cpp
struct Service {
  virtual ~Service() = default;
  virtual int fetch(int id);
};

int fakeFetch(Service *self, int id) { return 42; }   // `this` comes first

Service service, other;
{
  auto guard = cest::VTableGuard::forInstance(&service, &Service::fetch, &fakeFetch);
  useService(service);   // service.fetch(...) -> 42
  useService(other);     // other.fetch(...)   -> the real one
}                        // service's vptr is restored here

auto global = cest::VTableGuard::forClass(&service, &Service::fetch, &fakeFetch);
// every Service now uses fakeFetch, until `global` is destroyed
```

The replacement can also be given as a **template argument**. This form works on every platform, 32-bit Windows included, and for every method, those returning a class by value included, so prefer it:

```cpp
auto guard = cest::VTableGuard::forInstance<&fakeFetch>(&service, &Service::fetch);
auto global = cest::VTableGuard::forClass<&fakeFetch>(&service, &Service::fetch);
// with an explicit slot (see below): forInstanceSlot<&fakeFetch>(&service, slot),
// forClassSlot<&fakeFetch>(&service, slot)
```

With it, `VTableGuard` puts in the table a member function that calls `fakeFetch`, so the call follows the member calling convention. Passed as an argument, `fakeFetch` itself goes in the table, which only matches that convention on the 64-bit ABIs (see the caveats).

- **`forInstance`** copies the instance's table to the heap, replaces one slot in the copy, and points the instance's vptr at it. No code and no shared table changes.
- **`forClass`** replaces the slot in the class's table itself, so every instance is affected. The table's page is made writable for that. On Linux and macOS it stays writable afterwards, because its previous protection cannot be read back portably. Use it sparingly.
- **Other methods:**
  - `restore()` undoes the change early;
  - guards are move-only;
  - several guards can change the same method, and be destroyed in any order: the most recent one left is active;
  - `const` methods take a `const Class *` replacement.
- **The slot** of `&Class::method` is found automatically on the Itanium ABI (GCC and Clang on Linux and macOS, and MinGW). With the MSVC ABI (MSVC, clang-cl, Clang targeting `*-windows-msvc`), a pointer to a virtual method is a thunk that holds no index. Pass the slot yourself with `forInstanceSlot(instance, slot, replacement)` / `forClassSlot(...)`:
  - count the virtual functions in declaration order, from 0, including those inherited from bases;
  - a virtual destructor takes one slot with MSVC and two on Itanium;
  - overloads of the same name do not follow declaration order with MSVC, so avoid relying on them.

Caveats:

- The guard must not outlive the instance.
- One vptr at the start of the object is assumed. With multiple inheritance, pass a pointer to the base sub-object that declares the method.
- `typeid` and `dynamic_cast` keep working on the patched instance: the copied table keeps the RTTI pointer and the offset-to-top.
- The compiler skips the table when it can prove which function a call reaches (devirtualization):
  - when it sees the object's construction in the same function;
  - when the class is `final` or has internal linkage (declared in an anonymous namespace);
  - with LTO or `-fwhole-program`.

  Code under test that takes a `Service &` from elsewhere is called through the table.
- The replacement is a free function whose first parameter is the instance. Passed as an argument (`forInstance(&s, &Service::fetch, &fakeFetch)`), it goes in the table as is, which matches the member calling convention on the 64-bit ABIs only:
  - on MSVC, not for a method that returns a class by value (the hidden return pointer comes second for members);
  - on 32-bit Windows (MSVC and MinGW), methods are called with `__thiscall`, which a free function cannot follow, so this form does not compile there.

  Passed as a template argument (`forInstance<&fakeFetch>(&s, &Service::fetch)`), it works in both cases.
- Not thread-safe while a guard is created or destroyed.

### Why three tiers?
 
The original design goal was "cross-platform" + "mock everything (even non-virtual)" + "no inheritance". These three constraints cannot all be satisfied *cleanly* at the same time. Tier A (`Cest::Mock`) covers 95% of real unit-testing needs with zero compromise. Tier B (`Cest::Mock`) catches the remaining 5% with zero annotation cost in exchange for losing inlining. Tier C (`Cest::MockStrict`) gives you the same hot-patching power while keeping your test binary fully optimized, at the cost of one annotation per hot-patchable function.

## Command line

Every binary that defines `CEST_MAIN` accepts these options:

| Option | Description |
|---|---|
| `--reporter=<kind>[:<file>]` | Add a reporter. Repeatable. Kinds: `console` (default), `junit`, `github`, `json`, `tap` (see "Reporters"). |
| `--output=<file>` | Output file for a `junit` reporter that has no explicit file. Defaults to `results.xml`. |
| `--slow-threshold=<ms>` | Highlight in yellow the duration of every test slower than `<ms>` in the console reporter. |
| `--slowest[=<n>]` | After the summary, list the `<n>` slowest tests (default 10), slowest first, with their file. Ties are sorted by file, then path. Works with `-j`; with `--repeat`, each test counts with its slowest run. The slowest `beforeAll` / `afterAll` hooks follow, in a list of their own. |
| `--filter=<pattern>` | Run only the tests whose full path contains `<pattern>` (see "Filtering tests"). |
| `-e`, `--regex` | Treat the `--filter` and `--exclude` patterns as regular expressions. |
| `--exclude=<pattern>` | Leave out the tests whose full path contains `<pattern>` (see "Tags and exclusion"). |
| `--tag=<tag>` | Run only the tests with this tag. Repeatable: a test with any of them runs. |
| `--exclude-tag=<tag>` | Leave out the tests with this tag. Repeatable. Wins over `--tag`. |
| `--exact=<path>` | Run only the test whose full path is exactly `<path>`. Nothing in it is a pattern. Cannot be combined with `--filter`. |
| `--list-tests[=text\|json]` | Print the tests that would run, without running anything (see "Listing tests"). |
| `--summary-only` | Print a single line, `PASS 42 FAIL 0 SKIP 3 DURATION 1.400s`, instead of the per-test output. |
| `--seed=<N>` | Seed of the random test order. Printed at the top of every run. |
| `--no-random` | Run tests in registration order instead of shuffling them. |
| `-ff`, `--failed-first` | Run the tests that failed last time first. |
| `--failed-first-only` | Run only the tests that failed last time. |
| `--cache-path <dir>` | Directory of the failure cache. Defaults to `.cest-cache`. |
| `--no-cache` | Neither read nor write the failure cache. |
| `--shard=<index>/<total>` | Run only the tests of one shard (see "Sharding"). |
| `-j <n>`, `--jobs=<n>` | Run the tests in `<n>` worker processes; `0` = one per hardware thread (see "Parallel execution"). |
| `--isolate` | Run every test in its own process, so a crash fails that test only (see "Crashes and `--isolate`"). |
| `--timeout=<ms>` | Fail a test that runs longer than `<ms>` milliseconds, when neither the test nor its `describe` sets a timeout (see "Timeouts"). |
| `--bail[=<n>]` | Stop the run after `<n>` failed tests (default `1`); the rest is not run (see "Bail, repeat and retries"). |
| `--repeat=<n>` | Run all the tests `<n>` times, to shake out flaky ones. |
| `--retries=<n>` | Run a failing test up to `<n>` more times; it passes, marked flaky, if a run passes. |
| `-u`, `--update-snapshots` | Rewrite the snapshots that do not match, and remove the obsolete ones (see "Snapshot testing"). |
| `--ci` | Fail on a missing snapshot instead of writing it. |
| `--snapshot-dir=<dir>` | Keep the snapshot files in `<dir>` instead of `__snapshots__` next to each test file. |
| `-h`, `--help` | Print the usage. |

```bash
./cest_tests                                              # coloured console output
./cest_tests --slow-threshold=100                         # flag tests slower than 100 ms
./cest_tests --reporter=junit --output=results.xml        # JUnit XML only
./cest_tests --reporter=console --reporter=junit:results.xml   # both
./cest_tests --filter "MockFn"                            # only tests with "MockFn" in their path
./cest_tests --summary-only                               # one line, for scripts
```

### Filtering tests

`--filter` selects tests by their **full path**: the names of the enclosing `describe` blocks followed by the test name, joined with dots (`lifecycle hooks.nested suite.wraps outer hooks`). This is the same form the JUnit reporter uses for test names. The file a `TEST_SUITE` lives in is not part of the path.

```bash
./cest_tests --filter "nested suite"                 # substring, case sensitive
./cest_tests --filter "lifecycle hooks.nested suite"  # a whole describe
./cest_tests -e --filter "should.*throw"             # std::regex_search
./cest_tests --regex --filter "^matchers\.(toBe|toEqual)"
```

- The match is a plain substring search by default. With `-e` / `--regex` the pattern is searched with `std::regex_search`, so it does not need to match the whole path; anchor it with `^` / `$` if you want that. An invalid regular expression is reported and the run exits with `2`.
- Tests excluded by the filter are **not** reported as skipped; they are only counted, and the console summary ends with `Filtered: N tests excluded`. This keeps the output about the tests you asked for.
- The filter is applied **before** focus. `it.only` / `describe.only` are resolved among the tests that survived the filter, so a focused test that the filter removes does not silence the others.
- Hooks of a `describe` whose tests were all filtered out do not run.

### Tags and exclusion

Tags group tests across files by kind (slow, network, gpu), like Catch2's `[tags]`:

```cpp
it("downloads the index", fn, {.Tags = {"network", "slow"}});

describe("gpu", [] {
  cest::setTags({"gpu"});   // every test of the describe, nested ones included
  it("renders", fn);
});

TEST_SUITE("io") {
  cest::setTags({"io"});    // every test of the file's TEST_SUITE
}
```

```bash
./cest_tests --tag=slow                          # only tests tagged slow
./cest_tests --tag=gpu --tag=network             # tagged gpu or network
./cest_tests --exclude-tag=network               # everything but network tests
./cest_tests --filter=parser --exclude=parser.legacy
./cest_tests -e --exclude="^legacy[.]"           # -e makes --exclude a regex too
```

- **Inheritance:** a test has its own tags, then those of its `describe` blocks and of its `TEST_SUITE`, each once. `cest::setTags` can be called anywhere in the block, also after some of its tests.
- **Matching:** `--tag` keeps the tests with any of the given tags. `--exclude-tag` removes the tests with any of its tags, and wins over `--tag`. `--exclude` takes the same patterns as `--filter`, and is applied after it.
- **Counting:** tests left out are counted with the filtered ones (`Filtered: 3 tests excluded`). When nothing is left, the exit code is `2`, as for `--filter`.
- **With other options:** the selection is made before `--shard`, `--failed-first-only` and focus (`.only`), and works with `-j` and `--isolate`.
- **Listing:** `--list-tests` shows each test's tags after its path, `--list-tests=json` gives them as `"tags"`, and `cest_discover_tests` turns them into CTest labels (see "CTest and IDE integration").

### Random order

Tests that only pass when they run in a particular order are bugs waiting for a bad day. By default `cest` shuffles the order of:

- the `it` blocks of each `describe`,
- sibling `describe` blocks (and the `TEST_SUITE` files themselves),
- hooks of the **same kind** registered in one suite (two `beforeEach` in the same `describe`, say).

`beforeAll` / `afterAll` / `beforeEach` / `afterEach` keep wrapping the tests they belong to: only the order *among* hooks of one kind changes, never when they run relative to the tests.

Every randomized run prints its seed first:

```
Random seed: 482910337
```

If a run fails, replay exactly the same order with it:

```bash
./cest_tests --seed=482910337
```

The seed gives the same order on every platform: the shuffle is a Fisher–Yates driven directly by `std::mt19937_64`, not by `std::shuffle`, whose result differs between standard libraries. A seed copied from a Linux CI log reproduces on your Windows laptop.

Use `--no-random` to run in registration order (handy when debugging). With `--seed` and `--no-random` together the command line is rejected.

A test must not rely on a sibling having run before it. To check something once all the tests of a `describe` have run, use an `afterAll` instead of a last `it`:

```cpp
cest::describe("counts calls", []() {
  static int calls = 0;
  cest::afterEach([]() { ++calls; });

  cest::it("first", []() {});
  cest::it("second", []() {});

  cest::afterAll([]() { cest::expect(calls).toBe(2); });
});
```

When you drive the `Runner` yourself, randomization is off unless you call `Runner::instance().setRandomOrder(true)`; `run(argc, argv)` turns it on.

### Running failed tests first

After every run `cest` records the tests that failed in `.cest-cache/last-failures.txt`, one test path per line (the same dotted paths as `--filter`):

```
expect().toBe compares equality
lifecycle hooks.nested suite.wraps outer hooks
```

```bash
./cest_tests                     # a test fails; it is written to the cache
./cest_tests --failed-first      # ...so it runs first this time (-ff)
./cest_tests --failed-first-only # ...or run nothing else
```

- The **first run** creates the cache but does not reorder anything. A run in which every test passes empties it.
- `--failed-first` moves previously failed tests to the front **at every level of the tree**: a `describe` that contains one runs before its siblings, and inside it the failed tests run before the others. Hooks therefore keep wrapping their own tests. Failed tests keep their registration order; with `--seed` (the default), everything else is shuffled.
- `--failed-first-only` runs only the cached tests and reports the others in the `Filtered:` line. With an empty cache it runs everything.
- The filter (`--filter`) is applied first, then the failed tests are moved to the front, and `.only` is still respected.
- A run that executes only some of the tests (`--filter`, `.only`, `--failed-first-only`) keeps the failures of the tests it did not run, so it never "forgets" a failure it did not look at.
- A cache that cannot be read is reported as a warning and ignored. Tests that no longer exist are silently skipped.
- `--cache-path <dir>` moves the cache, `--no-cache` turns it off (it cannot be combined with `--failed-first`). The cache is local state: add `.cest-cache/` to your `.gitignore` and do not rely on it in CI.
- Several test binaries that run in the same directory share one cache; give each its own `--cache-path` (or use `--no-cache`) if that matters.

### Listing tests

`--list-tests` prints the full path of every test that would run, one per line, in registration order, followed by its tags (its own and inherited) when it has any. `--filter`, `--exact`, `.only` and `.skip` are applied first, and nothing runs: no test and no hook. Skipped tests are listed, because they would be reported as skipped.

```text
files.reads big files  [slow]
network.uploads  [slow, fixture, network]
math.adds
```

The text form is meant for people; tools should read `--list-tests=json`, which gives the path and the tags apart.

```bash
./cest_tests --list-tests --filter "MockFn"
./cest_tests --list-tests=json
```

```json
{"tests": [
  {"path": "math.adds two numbers", "file": "/src/tests/test_math.cpp", "skipped": false, "focused": false},
  {"path": "math.later", "file": "/src/tests/test_math.cpp", "skipped": true, "focused": false}
]}
```

`focused` is `true` when focus mode (`.only`) selected the test. `--exact="math.adds two numbers"` then runs just that test, whatever characters its name contains. Tools use this to run one test at a time. On Windows, binaries built with `CEST_MAIN` read their arguments in UTF-8, so `--exact` and `--filter` also match non-ASCII names. If you write your own `main`, pass it `cest::cli::utf8Arguments(argc, argv)` to get the same behaviour.

### Sharding

`--shard=<index>/<total>` runs only part of the tests, so a large suite can be split across CI machines. Each machine runs a different `index` from `1` to `total`. The shards are disjoint, and together they run every test.

```bash
./cest_tests --shard=1/4                            # machine 1 of 4
CEST_SHARD_INDEX=1 CEST_TOTAL_SHARDS=4 ./cest_tests # the same
```

```yaml
# GitHub Actions
strategy:
  matrix:
    shard: [1, 2, 3, 4]
steps:
  - run: ./build/cest_tests --shard=${{ matrix.shard }}/4
```

- A test goes to shard `fnv1a(path) % total + 1`, computed from its full path. It stays on the same shard when other tests are added or removed, and it is on the same shard on every platform.
- Sharding is applied after `--filter`, `--exact` and `--failed-first-only`, and before ordering and focus. The tests of the other shards are counted on the `Filtered:` line, and `--list-tests` lists the shard's tests only.
- Focus (`.only`) is resolved inside each shard. A shard that does not contain the focused test runs its own tests normally, so do not leave `.only` in code that runs sharded.
- A shard with no tests exits with `0` and says so on standard error. A filter that matches nothing still exits with `2`.
- The flag wins over the environment variables. `index` starts at `1`, and invalid values exit with `2`. The two variables must be set together.

### Crashes and `--isolate`

A segmentation fault or an `abort()` used to end the run with no summary and no test name. Cest now catches them:
- on Linux and macOS, `SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL` and `SIGBUS`, on an alternate stack so a stack overflow is caught too;
- on Windows, unhandled structured exceptions and `abort()`;
- on every platform, `std::exit` (and `std::quick_exit`, except on macOS) called by a test or a hook.

When a crash happens, Cest:

- prints the test (or hook) that was running: `cest: test "parser.reads a file" crashed: SIGSEGV (segmentation fault)`;
- reports that test as failed (`crashed: ...`). The JUnit reporter writes it as `<error type="Crash">` and still writes its file;
- records the crash in the failure cache, so `--failed-first` runs that test first next time;
- exits with code `4`.

The tests after the crash do not run. To keep going, use `--isolate`:

```bash
./cest_tests --isolate
```

`--isolate` runs every test in its own child process. The parent runs the binary again with `--exact=<path>`, so it works the same on every platform. A crash then fails that test only (`crashed: SIGSEGV`, or `access violation (0xC0000005)` on Windows), and the run goes on. The exit code is `1` if any test failed or crashed.

- **Hooks:** `beforeAll` and `afterAll` run in each child, around its one test, and not in the parent.
- **Output:** what a failing or crashing test printed is shown under its failure. The output of passing tests is not shown.
- **Order:** filtering, sharding, focus, ordering and the failure cache work as usual. They are applied in the parent.
- **Cost:** one process per test, so `--isolate` is slower. Use it when a suite has a test that crashes, or to find one.

If you write your own `main` and call `Runner::run(argc, argv)`, `--isolate` works as long as the binary accepts the same arguments when it is run again.

### Parallel execution

```bash
./cest_tests -j 8     # 8 worker processes
./cest_tests -j 0     # one per hardware thread
```

`-j <n>` (or `--jobs=<n>`) runs the tests in `<n>` worker processes. Processes rather than threads, because tests share global state, and `hotpatch()` and `VTableGuard::forClass` rewrite code or tables for the whole process.

- **Output:** this process keeps the reporters. It shows the results in the order of a sequential run, by file and `describe` block, and with the same seed (`--seed`). The JUnit file, the failure cache, `--filter`, `--shard` and `.only` work as usual.
- **Chunks:** the tests are cut into chunks of consecutive tests, about four per worker. Each worker process runs one chunk, and a free worker takes the next chunk.
- **`beforeAll` / `afterAll` run once per chunk** that has tests of the suite, not once per run. A suite whose tests are spread over three chunks runs its `beforeAll` three times, in three processes. A `beforeAll` that sets up something for all the tests of the suite still works. A `beforeAll` that must run only once per run (a shared database, a port, a file) needs its own guard, for example a file lock or a name made unique with the process id.
- **Shared resources:** the tests of different chunks run at the same time. Tests that use the same file, port or directory must not run with `-j`, or must use names of their own.
- **Crashes and timeouts:** they fail their test only. The worker's remaining tests go to a new worker process. A crash in a `beforeAll` fails the first test after it, and the worker's other tests run in a new process.
- **Durations:** each worker times its own tests, so the reported durations do not include process start-up.

### Snapshot testing

A snapshot test records the printed form of a value on its first run, and compares against it on the next runs. It makes large outputs (generated text, reports, serialized objects) cheap to test.

```cpp
it("renders the invoice", [] {
  expect(renderInvoice(order)).toMatchSnapshot();
  expect(order.lines()).toMatchSnapshot("lines");   // a named snapshot
});
```

- **Where:** snapshots are stored next to the test file, in `__snapshots__/<file>.snap`, for example `tests/__snapshots__/test_invoice.cpp.snap`. Commit them with the tests. `--snapshot-dir=<dir>` puts the files in `<dir>` instead.
- **Keys:** each snapshot is keyed by the test path and by its number in the test (`1`, `2`, ... in the order of the calls), or by the name given to `toMatchSnapshot`.
- **What is stored:** a string is stored as its text. Any other value is stored as Cest prints it, with `cest::Printer` (see "Printing values").
- **First run:** the snapshot is written and the test passes. The summary says `Snapshots: 1 written, 1 total`.
- **Later runs:** a different value fails the test with both texts and the first difference:

  ```
  expect("Total: 43").toMatchSnapshot()
    snapshot "1" of "invoice.renders" does not match tests/__snapshots__/test_invoice.cpp.snap
    - snapshot: Total: 42
    + received: Total: 43
    --update-snapshots (-u) rewrites it
  ```

- **`-u` / `--update-snapshots`:** rewrites the snapshots that do not match.
- **Obsolete snapshots:** a snapshot is obsolete when its test no longer exists, or when its test passed without using it. Obsolete snapshots are listed and counted (`1 obsolete`) but kept; `-u` removes them. The snapshots of tests that did not run (`--filter`, `--shard`, `.skip`) are never obsolete. A snapshot file is checked for obsolete snapshots when one of its tests uses a snapshot, or when it belongs to a `TEST_SUITE` file.
- **`--ci`:** a missing snapshot fails instead of being written, so that a CI run cannot pass by recording new snapshots.
- **`-j` and `--isolate`:** the child processes report their snapshots to the parent, which writes the files once at the end of the run.
- **File format:** stable, so that diffs in code review stay small. Snapshots are sorted by test and name, lines end with LF, and each value line starts with `| `:

  ```
  # Cest snapshots, v1. Update them with --update-snapshots (-u).

  test: invoice.renders
  name: 1
  | Total: 42
  ```

`.Not().toMatchSnapshot()` is an error: a snapshot has no negated form.

### Death tests

Code that calls `std::exit`, `std::abort`, a failing `assert` or `std::terminate` ends the process, so it cannot run inside a test as is. A death expectation runs the callable in a child process and checks how that process ended.

```cpp
expect(Void([] { parseConfig("broken"); })).toAbort();
expect(Void([] { runCli({"--bad"}); })).toExit(2);
expect(Void([] { runCli({"--bad"}); })).toExitWithOutput(2, "unknown option");
expect(Void([] { runCli({"--help"}); })).Not().toExit(2);
```

| Matcher | Passes when the callable |
|---|---|
| `toAbort()` | aborts: `std::abort()`, a failed `assert`, `std::terminate()` (`SIGABRT`; on Windows, the CRT's abort). |
| `toExit(code)` | ends the process with exit code `code`: `std::exit`, `std::quick_exit`, `_exit`. |
| `toExitWithOutput(code, text)` | does the same, and what it printed (stdout and stderr) contains `text`. |

On failure, the message says how the callable really ended (it returned, threw, crashed, aborted, or exited with another code), followed by what the child printed:

```
expect(Value).toExit(2)
  the callable exited with code 1
  output of the isolated process:
    about to exit
```

How it runs:

- **Linux and macOS:** the test `fork()`s, and the child runs the callable. Like any `fork()` in a multi-threaded program, only the calling thread exists in the child. So the callable must not wait on another thread, or on a lock that one held when the test forked. GoogleTest's "fast" death tests share this caveat.
- **Windows:** there is no `fork()`, so the test binary is run again with `--exact=<this test>`. That child runs the test up to this death expectation, which it runs for real, and skips the others. So the code before a death expectation in the same test runs again in the child: keep it free of external side effects (files, network).
- **The parent is unaffected:** what the callable changes (globals, files it opened) stays in the child.
- Several death expectations can share one test.
- **AddressSanitizer** turns a segmentation fault into exit code `1`, so a callable that crashes does not report a crash there.

### Timeouts

A test that deadlocks or loops forever used to hang the run until CI killed it, with no clue about which test hung. A timeout fails it instead.

```cpp
using namespace std::chrono_literals;

it("answers quickly", [] { /* ... */ }, {.Timeout = 500ms});

describe("network", [] {
  cest::setTimeout(2s);   // default for the tests of this describe, and of nested ones
  it("downloads", [] { /* ... */ });
});
```

```bash
./cest_tests --timeout=5000   # default for every other test, in milliseconds
```

- **Which timeout applies:** the most specific one. First the test's own (`{.Timeout = ...}`, also on `it.skip` / `it.only`), then the nearest `cest::setTimeout` of an enclosing `describe` or `TEST_SUITE`, then `--timeout`. `0` means "inherit".
- **What it covers:** the test body and its `beforeEach` / `afterEach` hooks, like the duration shown by the console reporter.
- **When a test times out:** a C++ thread cannot be stopped safely, so a watchdog thread reports `cest: test "network.downloads" timed out after 2000 ms`. It fails the test, lets the reporters finish (the JUnit file is written), and ends the process with exit code `4`, like a crash. The tests after it do not run.
- **With `--isolate`:** only the child running that test ends, and the run goes on (exit code `1`). `--timeout` is passed on to the children.
- **Cost:** the watchdog thread only exists when some timeout is set.

### Bail, repeat and retries

```bash
./cest_tests --bail          # stop at the first failed test
./cest_tests --bail=5        # ... or at the fifth
./cest_tests --repeat=100    # run everything 100 times, each with a new random order
./cest_tests --retries=2     # give each failing test two more chances
```

```cpp
it("talks to the flaky service", [] { /* ... */ }, {.Retries = 3});
```

- **`--bail`:** once `<n>` tests have failed, no other test starts, and the summary says `cest: stopped after 1 failed test(s) (--bail)`. With `-j`, the tests already running in other workers finish, but their results are not reported.
- **`--repeat`:** each run prints `cest: run 2 of 100` and its own report; the last line counts the runs that failed, `cest: 100 run(s), 2 failed (run 17, 64)`. Every run uses a new seed unless `--seed` fixes it. The exit code is that of the first failing run. With `--bail`, the first failing run is the last.
- **Retries:** a failing test runs again, with its `beforeEach` / `afterEach` hooks, up to its retry count: first the test's own (`{.Retries = n}`, `-1` meaning "inherit"), then `--retries`. If a run passes, the test passes and the console marks it `(flaky: passed on attempt 2)`. The JUnit report puts the first failure in the test's `<system-out>`. If no run passes, the last failure is reported, followed by `failed 3 attempts`.
- **Where retries happen:** in the process running the test, also with `--isolate` and `-j`. A crash or a timeout is not retried.

### Asynchronous tests

A test whose work finishes on another thread (a thread pool, a callback, an event loop) takes a `cest::Done`, as with Mocha's `done`. The test ends when `done()` is called:

```cpp
it("calls back", [](cest::Done done) {
  client.fetch("/x", [done](Response r) {
    expect(r.status).toBe(200);   // a failure here fails the test
    done();
  });
}, {.Timeout = 2s});
```

- **`done()`** ends the test. `done("message")` or `done(std::exception_ptr)` ends it with a failure. `Done` is copyable and thread-safe: give copies to callbacks.
- **Failures on other threads:** while the test waits, a failing `expect()` on another thread is recorded for the test (it does not throw there) and ends the wait. The test fails with its message and location.
- **How long it waits:** until `done()`, or until the test's timeout (see "Timeouts"), which then fails it as for any test. Without a timeout, it fails after 5 seconds with `done() was not called within 5000 ms`.

Futures have matchers of their own, which wait at most the test's timeout (5 seconds without one):

```cpp
expect(std::async(compute)).resolvesTo(42);
expect(std::async(compute)).resolvesToSatisfy([](int v) { return v > 0; });
expect(std::async(save)).resolves();                            // std::future<void> too
expect(std::async(failing)).rejectsWith<std::runtime_error>();  // or a base class
expect(future).Not().resolvesTo(0);
```

They take a `std::future` or a `std::shared_future`. A `std::future` can be read once, so its expectation consumes it.

**Threading caveats:**

- Only one asynchronous test runs at a time in a process. With `-j`, each worker is a separate process, so this does not limit parallel runs.
- A thread that outlives its test must not touch the test's data or call `expect()`: once the test has ended, a failure there is thrown on that thread and terminates the program. Join your threads, or make sure they are done when `done()` is called.
- Hooks (`beforeEach`, `afterEach`) are synchronous: they run before the test body and after `done()`.

### CTest and IDE integration

`cest_discover_tests()` registers one CTest test per `it`, like CMake's `gtest_discover_tests()`. `ctest -R` can then run a single test, CTest's `-j` runs them in parallel, and IDE test explorers built on CTest list each test (VS Code with CMake Tools or C++ TestMate, CLion, Visual Studio).

```cmake
find_package(Cest CONFIG REQUIRED)   # or add_subdirectory / FetchContent
enable_testing()

add_executable(my_tests tests/main.cpp tests/test_math.cpp)
target_link_libraries(my_tests PRIVATE Cest::Cest)

cest_discover_tests(my_tests)
```

```bash
ctest -N                        # lists "math.adds two numbers", ...
ctest -R "^math[.]" -j 8
```

After each build of `my_tests`, its tests are listed with `--list-tests=json`. Each one is registered as `my_tests --exact=<path> --no-random --no-cache`, under its full path as the name. Skipped tests are registered as disabled. Tags become CTest labels, so `ctest -L slow` runs the tests tagged `slow` (and `ctest -LE network` leaves out those tagged `network`). Options:

| Option | Description |
|---|---|
| `EXTRA_ARGS <arg>...` | More arguments for every test run, e.g. `--slow-threshold=100`. |
| `WORKING_DIRECTORY <dir>` | Where the tests run. Defaults to the current binary directory. |
| `TEST_PREFIX <prefix>` / `TEST_SUFFIX <suffix>` | Added around every test name, to tell several binaries apart (`TEST_PREFIX "unit: "`). |
| `PROPERTIES <name> <value>...` | Test properties set on every test, e.g. `LABELS unit TIMEOUT 10`. The tags of a test are added to these `LABELS`. |
| `TEST_LIST <variable>` | CTest variable that receives the test names. Defaults to `<target>_TESTS`. |
| `DISCOVERY_TIMEOUT <seconds>` | How long listing may take. Defaults to 30. |
| `DISCOVERY_MODE POST_BUILD\|PRE_TEST` | List after the build (default), or when `ctest` starts. Use `PRE_TEST` when the binary cannot run at build time, for example when cross-compiling with an emulator. |

Every test then runs in its own process, so a test must not depend on another one having run first. Hooks still run around it: `beforeAll` and `afterAll` of its `describe` blocks run in that process too.

### Exit codes

| Code | Meaning |
|---|---|
| `0` | Every test that ran passed (skipped tests do not count as failures). |
| `1` | At least one test failed. This includes a `beforeEach` / `afterEach` that threw, because it fails the test it belongs to. |
| `2` | The command line is invalid, **or** `--filter` / `--exact` matched no test (also with `--list-tests`). Tell them apart with the message on standard error / the `Filtered:` line. An empty shard is not an error: it exits with `0`. |
| `3` | A `beforeAll` / `afterAll` threw and no test failed. |
| `4` | A test or hook crashed (segmentation fault, `abort()`, unhandled Windows exception) or called `std::exit`, or a test timed out, without `--isolate`. See "Crashes and `--isolate`" and "Timeouts". |

If a test failed *and* a hook threw, the code is `1`. A throwing hook does not abort the run: the remaining tests still execute and the error is reported next to them.

## Reporters

A reporter receives the events of a run (suites entered, tests passed, failed or skipped, hooks that threw) and decides what to do with them. The `Runner` fans every event out to all registered reporters.

### Console reporter

The default. It prints a Jest-style tree, a summary of the failures and the totals. Every test shows its duration, measured around the test body **and** its `beforeEach` / `afterEach` hooks: `(12 ms)`, or `(<1 ms)` for anything faster. With `--slow-threshold=<ms>` the duration of slower tests is printed in yellow. Set `NO_COLOR=1` to disable colours.

`--slowest[=<n>]` adds the slowest tests after the summary (passed and failed ones; skipped tests do not run), with the same durations:

```text
Slowest 3 tests:
     1.204 s  network.downloads the index  tests/test_network.cpp
     0.630 s  parser.parses a 10 MB file   tests/test_parser.cpp
     0.002 s  parser.parses an empty file  tests/test_parser.cpp
```

`beforeAll` and `afterAll` hooks are not part of any test's duration, so they get a list of their own, one line per suite and kind of hook (all the `beforeAll` hooks of a suite count together). Suites without such hooks are not listed:

```text
Slowest 2 beforeAll / afterAll hooks:
     2.310 s  database (beforeAll)  tests/test_database.cpp
     0.140 s  database (afterAll)   tests/test_database.cpp
```

With `--isolate` and `-j`, the child processes run the hooks, so a hook can run more than once; like a test with `--repeat`, it counts with its slowest run. Reporters receive these durations through `onHookTimed`.

`ConsoleReporter(/*useTable=*/true)` prints the totals as a bordered table instead. Drawing it needs [tabulate](https://github.com/p-ranav/tabulate), the only optional dependency of Cest; without it, the table falls back to the default summary.

- **CMake.** The `CEST_WITH_TABULATE` option is `ON` when `find_package(tabulate)` succeeds, and `Cest::Cest` then links tabulate. Pass `-DCEST_WITH_TABULATE=OFF` to build without it even if it is installed. Either way, `Cest::Cest` defines `CEST_WITH_TABULATE` or `CEST_NO_TABULATE`, so the include path never decides.
- **vcpkg.** Install the `table` feature (`cest[table]`). In this repository's manifest it is a default feature. Configure with `-DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON` to leave it out.
- **Without CMake** (the single header, or `-I include`). Cest uses tabulate when `<tabulate/table.hpp>` can be included (`__has_include`). Define `CEST_NO_TABULATE` to leave it out, or `CEST_WITH_TABULATE` to require it. tabulate may warn under strict flags when it is not a system include (`-isystem`, `/external:I`).

### JUnit XML reporter

Every CI system understands JUnit XML. `--reporter=junit` writes one `<testsuite>` per `TEST_SUITE` file:

```xml
<testsuites name="cest" tests="6" failures="1" errors="1" skipped="1" time="0.049">
  <testsuite name="tests/test_core.cpp" tests="6" ...>
    <testcase classname="test_core"
              name="lifecycle hooks.nested suite.wraps outer hooks"
              file="tests/test_core.cpp" time="0.000"/>
    <testcase classname="test_core" name="..." file="tests/test_core.cpp" time="0.000">
      <failure message="expect(1).toBe(2)" type="AssertionError">...</failure>
    </testcase>
  </testsuite>
</testsuites>
```

- Nested `describe` blocks are flattened into dotted names: `lifecycle hooks.nested suite.wraps outer hooks`.
- The file path (as given by `__FILE__`) is the `<testsuite>` name and the `file` attribute of each `<testcase>`, which lets CI tools link a failure to its file. The `classname` is the file name without its extension (`test_core`).
- A failing test is a `<failure>`. A hook that throws is an `<error>` on a test case named after the suite and the hook (`outer.afterAll`). A skipped test is `<skipped/>`.
- Names and messages are XML-escaped (`& < > " '`), and characters that are illegal in XML 1.0 are replaced with `?`.
- Missing parent directories of the output file are created.
- The CI job validates the report against [`.github/schemas/junit.xsd`](.github/schemas/junit.xsd) with `xmllint`, uploads it as an artifact and turns failures into annotations on the pull request.

### GitHub Actions annotations

`--reporter=github` prints one [workflow command](https://docs.github.com/actions/using-workflows/workflow-commands-for-github-actions) per failed or crashed test and per hook error. GitHub shows them in the job summary and in the pull request diff, at the line of the failing `expect()`:

```
::error file=tests/test_math.cpp,line=12,title=math.divides::expect(1).toBe(2)
```

- **Where:** the file and line of the failing assertion. Without one (a crash, an exception, a hook error), the annotation is on the test's file, without a line.
- **Paths:** a file under `$GITHUB_WORKSPACE` is given relative to it, as GitHub expects.
- **Escaping:** messages and properties are escaped as GitHub requires (`%`, newlines, and `:` / `,` in properties), so multi-line messages stay one annotation.
- **Usage:** add it next to the console reporter in the workflow, for example `./cest_tests --reporter=console --reporter=github`. It writes to standard output, or to a file with `--reporter=github:<file>`.

### JSON report

`--reporter=json` writes the whole run as one JSON document, on standard output or in `--reporter=json:<file>`. Like `jest --json`, it is meant for tools. The schema is stable; a change that is not backward compatible bumps `version`.

```json
{
  "version": 1,
  "success": false,
  "seed": 1234,
  "durationMs": 12.345,
  "totals": {"passed": 2, "failed": 1, "skipped": 1, "todo": 1, "total": 5},
  "tests": [
    {"path": "math.divides", "file": "tests/test_math.cpp", "status": "failed",
     "durationMs": 0.012, "attempts": 1, "message": "expect(1).toBe(2)",
     "location": {"file": "tests/test_math.cpp", "line": 12}}
  ],
  "hookErrors": [
    {"path": "math.afterAll", "file": "tests/test_math.cpp", "status": "hookError",
     "durationMs": 0.000, "attempts": 1, "message": "afterAll threw: boom",
     "location": null}
  ],
  "benchmarks": [
    {"name": "std::sort 10k", "test": "sorting.sorts quickly", "skipped": false,
     "samples": 100, "iterations": 1, "meanNs": 412300.000, "stdDevNs": 8100.000,
     "minNs": 401000.000, "medianNs": 410200.000}
  ]
}
```

- **`seed`:** the seed of the random order, or `null` with `--no-random`.
- **`tests`:** every reported test, in run order. `status` is `passed`, `failed`, `skipped`, `todo` or `crashed`. `attempts` is more than `1` for a test that passed when retried. `message` is `null` unless the test failed. `location` is `null` when the failure has no assertion location. `path` and `file` are as in the JUnit report.
- **`hookErrors`:** the hooks that threw, with `path` set to `<describe>.<hook>`.
- **`benchmarks`:** every `cest::bench` (see "Benchmarks"). A skipped one has only `name`, `test` and `"skipped": true`. The times are per iteration, in nanoseconds.

### TAP reporter

`--reporter=tap` writes [TAP version 14](https://testanything.org/tap-version-14-specification.html), the Test Anything Protocol that many harnesses read (`prove`, `tap-parser`, ...), on standard output or in `--reporter=tap:<file>`.

```
TAP version 14
1..4
ok 1 - math.adds
not ok 2 - math.divides
  ---
  message: |-
    expect(1).toBe(2)
  severity: fail
  at:
    file: "tests/test_math.cpp"
    line: 12
  ...
ok 3 - math.later # SKIP
not ok 4 - math.roots # TODO
```

A crash has `severity: crashed`, a hook error is a failed test point of its own, and `#` in names is escaped.

### Combining reporters

All reporters can be combined, and they all work with `--isolate` and `-j`: the children report to the parent, which feeds the reporters in order. When several reporters write to standard output, give the others a file: `--reporter=console --reporter=json:report.json --reporter=tap:report.tap`.

### Writing a custom reporter

Derive from `cest::reporters::IReporter` (`#include <cest/reporters/i_reporter.hpp>`) and register an instance on the `Runner`. This is the one place in `cest` where a virtual interface is intended: it is output, not mock substitution.

```cpp
#include <cest/core.hpp>

class DotReporter : public cest::reporters::IReporter {
public:
  void onFocussed() override {}
  void onRunStart(uint64_t, bool) override {}
  void onSuiteStart(const cest::utils::Suite &, int) override {}
  void onSuiteEnd(const cest::utils::Suite &, int) override {}
  void onTestPass(const cest::utils::TestCase &,
                  std::chrono::nanoseconds) override { std::cout << '.'; }
  void onTestFail(const cest::utils::TestCase &, const std::string &,
                  std::chrono::nanoseconds) override { std::cout << 'F'; }
  void onTestSkip(const cest::utils::TestCase &) override { std::cout << 's'; }
  void onHookError(const cest::utils::Suite &, const std::string &,
                   const std::string &) override { std::cout << 'E'; }
  void onRunEnd(int passed, int failed, int skipped) override {
    std::cout << "\n" << passed << " passed, " << failed << " failed, "
              << skipped << " skipped\n";
  }
};
```

Register it before the run. Without `CEST_MAIN`, write your own `main`; the `Runner` accepts several reporters at once:

```cpp
int main() {
  auto &runner = cest::Runner::instance();
  runner.addReporter(std::make_shared<DotReporter>());
  runner.addReporter(std::make_shared<cest::reporters::JUnitReporter>("results.xml"));
  return runner.run();   // run(argc, argv) would reset the reporters from the command line
}
```

#### Event contract

Events are delivered in this order, and **all** of them are pure virtual so a new event cannot be silently ignored:

```
onRunStart(seed, passed)
  [ onFocussed() ]                        only if some test or suite is focussed
  onSuiteStart(suite, depth)              depth-first; the TEST_SUITE wrapper has
                                          suite.IsTestSuiteRoot == true and carries
                                          the source file in suite.File
    onTestPass(test, duration)
    onTestFail(test, message, duration)   one of these three per test
    onTestSkip(test)
    onHookError(suite, hookName, message) beforeAll / afterAll / beforeEach / afterEach
    ... nested onSuiteStart / onSuiteEnd ...
  onSuiteEnd(suite, depth)
onRunEnd(passed, failed, skipped)
```

- `duration` is measured with `std::chrono::steady_clock` around the test body and its `beforeEach` / `afterEach` hooks. Skipped tests have no duration.
- The synthetic root suite and unnamed suites do not produce `onSuiteStart` / `onSuiteEnd`.
- A `beforeEach` or `afterEach` that throws is reported through `onHookError` **and** fails the test it belongs to (`onTestFail`).
- Reporters must not throw. Keep the work in `onRunEnd` if you need the whole run (the JUnit reporter does).

## Code coverage

`cest` does not ship a coverage collector: it wires CMake to the one your
compiler already has.

```bash
cmake -B build -DBUILD_TESTS=ON -DCEST_ENABLE_COVERAGE=ON
cmake --build build
cmake --build build --target coverage
```

`CEST_ENABLE_COVERAGE=ON` adds the instrumentation flags (`-O0 -g` too, so the
numbers mean something):

| Compiler | Flags | Report tools |
| --- | --- | --- |
| GCC | `--coverage` | `lcov` + `genhtml` |
| Clang | `-fprofile-instr-generate -fcoverage-mapping` | `llvm-cov`, `llvm-profdata` |
| MSVC | none — not supported natively, a warning is printed | use Clang-CL, or an external tool such as OpenCppCoverage |

The `coverage` target runs `ctest`, then writes `build/coverage/coverage.lcov`
and an HTML report in `build/coverage/html/` (open `index.html`). If the report
tools are missing, configuring prints a warning and the target is not created.

**Exclusions.** Percentages are only meaningful if they describe *your* code, so
the report leaves out the framework headers (`include/cest/`), `examples/`,
`tests/`, vcpkg packages and system headers. Change the list with the cache
variable `CEST_COVERAGE_EXCLUDE`, or per target with `EXCLUDE`. To measure
`cest` itself, configure with `-DCEST_COVERAGE_INCLUDE_FRAMEWORK=ON`.

**Totals and threshold.** After the lcov or llvm-cov summary, the target prints its own totals:

```text
-- Coverage: lines 93.6% (6448 of 6888)
-- Coverage: functions 93.4% (751 of 804)
-- Coverage: branches 86.8% (2445 of 2816)
```

- **What they count:** these count each function of the source once, hit when any of its instantiations ran. lcov and llvm-cov count every template instantiation, which makes header-only code look less covered than it is.
- **The threshold:** `-DCEST_COVERAGE_FAIL_UNDER=90` makes the target fail when lines or functions are under 90%, and `CEST_COVERAGE_FAIL_UNDER_BRANCHES` does the same for branches. Both take whole percentages. The repository's own jobs use 90% for lines and functions and 80% for branches with GCC, and 90% for all three with Clang.
- **Branches:** branch coverage is collected by default; turn `CEST_COVERAGE_BRANCHES` off to skip it with GCC.
- **GCC and Clang count branches differently.** llvm-cov counts the conditions written in the source. gcov counts the edges of the compiled code, and every call that may throw also gets edges to its exception cleanups, which tests cannot reach on purpose. The same run of this repository's tests gives 90.4% of branches with Clang and about 80% with GCC, with lcov's `--filter branch`. lcov 2's exception options (`--rc no_exception_branch=1`, `--filter exception`) remove none of these edges with GCC 15. Set a lower branch threshold for GCC than for Clang, as this repository does (80% and 90%).
- **Abrupt exits:** in a coverage build, the counters are also written before a crashing, timed-out or death-test child process ends with `_Exit`, so the code those children run counts.

**In your own project**, create the target from your test executables:

```cmake
include(CestCoverage)            # from cest's cmake/Modules
cest_enable_coverage_flags()     # before the targets you want instrumented
# ... add_executable(my_tests ...) and add_test(...) ...
cest_add_coverage_target(coverage DEPENDS my_tests EXCLUDE "*/generated/*")
```

**GitHub Actions** (this is what the repository's own `coverage` job does; swap
the last step for Codecov if you use it):

```yaml
- run: sudo apt-get install -y lcov
- run: cmake -B build -DBUILD_TESTS=ON -DCEST_ENABLE_COVERAGE=ON
- run: cmake --build build --parallel
- run: cmake --build build --target coverage
- uses: actions/upload-artifact@v5
  with: { name: coverage-report, path: build/coverage/ }
# or:
- uses: codecov/codecov-action@v5
  with:
    files: build/coverage/coverage.lcov
    token: ${{ secrets.CODECOV_TOKEN }}
```

**This repository on Codecov.** Each published release runs `release.yml`,
which sends four coverage reports to
[Codecov](https://codecov.io/gh/GuillaumeLaurin/Cest), each under its own flag
and badge: `gcc` (lcov), `clang` and `macos-clang` (llvm-cov), and `msvc`
([OpenCppCoverage](https://github.com/OpenCppCoverage/OpenCppCoverage), which
counts lines only). It also sends the `ctest --output-junit` results of every
platform to Codecov's Tests tab. The badges show the last release; the
coverage gates run in CI on every PR.

Line coverage is a floor, not a target: a suite can execute every line and still
miss most branches.

## Try it in one minute

### Single header

`cest.hpp` is all of Cest in one file: the core, the reporters, the fixtures and the mocks. Download it from the assets of a [GitHub release](https://github.com/GuillaumeLaurin/Cest/releases) into `single_include/cest/` of your project, or generate it from a clone with `python3 tools/amalgamate.py`.

```cpp
// my_tests.cpp
#define CEST_MAIN          // in one source file only: it defines main()
#include "cest/cest.hpp"

TEST_SUITE(Math) {
  cest::describe("addition", [] {
    cest::it("adds two numbers", [] { cest::expect(2 + 2).toBe(4); });
  });
}
```

```bash
g++ -std=c++20 -pthread -I single_include my_tests.cpp -o my_tests && ./my_tests
```

Cest uses threads (timeouts, asynchronous tests, `-j`): pass `-pthread` on Linux and FreeBSD. With CMake, `Cest::Cest` links `Threads::Threads` for you.

To try Cest without installing anything, use [Compiler Explorer](https://godbolt.org). Choose a C++20 compiler, add `-std=c++20` to the compiler options, and include the single header by URL:

```cpp
#define CEST_MAIN
#include <https://github.com/GuillaumeLaurin/Cest/releases/latest/download/cest.hpp>
```

Then turn on "Execute the code" to see the output. Hot-patching (`hotpatch()`, see [Mocking](#mocking)) also needs the compile flags of `Cest::Mock`, so with the single header add `-O0 -fno-inline` yourself.

The file is generated by `tools/amalgamate.py` from `include/` and is not committed. Every published release generates it, runs the single-header tests against it (`-DCEST_SINGLE_HEADER_TESTS=ON`, which needs the generated file) and attaches it. To test the single header before tagging, run the Release workflow by hand: it runs the same tests and uploads nothing.

### FetchContent

With CMake, `FetchContent` downloads Cest at configure time. There is nothing to install, and tabulate is used only if it is found (see [Console reporter](#console-reporter)).

```cmake
cmake_minimum_required(VERSION 3.25)
project(my_project CXX)

include(FetchContent)
FetchContent_Declare(cest
  GIT_REPOSITORY https://github.com/GuillaumeLaurin/Cest.git
  GIT_TAG        main          # or a release tag
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(cest)

add_executable(my_tests my_tests.cpp)
target_link_libraries(my_tests PRIVATE Cest::Cest)   # or Cest::Mock / Cest::MockStrict

enable_testing()
add_test(NAME my_tests COMMAND my_tests)
```

[`examples/fetchcontent`](examples/fetchcontent) is this project; CI builds it on every change.

## Install via vcpkg

`cest` is packaged as a vcpkg port (Windows, Linux and macOS, x64 and arm64).
It is header-only and has no required dependency.

```bash
vcpkg install cest           # no dependency
vcpkg install cest[table]    # with tabulate, for the bordered summary (see "Console reporter")
```

> **Status.** The port lives in this repository under
> [`cmake/vcpkg/ports/cest`](cmake/vcpkg/ports/cest) and has not been merged into
> the official vcpkg registry yet. Until it is, install it from this repository
> as an overlay port:
>
> ```bash
> vcpkg install cest --overlay-ports=<path-to-cest>/cmake/vcpkg/ports
> ```
>
> The port downloads the release tag of its version (`v` + the `version` of
> its `vcpkg.json`). To build a checkout instead (to test a change to the port
> or to the install rules), write an overlay port that points at it:
>
> ```bash
> python3 tools/vcpkg_overlay.py <dir>
> vcpkg install cest --classic --overlay-ports=<dir>
> ```

In **manifest mode**, add it to your `vcpkg.json`:

```json
{
  "dependencies": ["cest"]
}
```

(plus `"vcpkg-configuration"` pointing at the overlay while the port is not in
the registry: `{ "overlay-ports": ["<path-to-cest>/cmake/vcpkg/ports"] }`.)

Then configure your project with the vcpkg toolchain file and link a target:

```bash
cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg-root>/scripts/buildsystems/vcpkg.cmake
cmake --build build
ctest --test-dir build
```

```cmake
cmake_minimum_required(VERSION 3.25)
project(my_tests CXX)

find_package(Cest CONFIG REQUIRED)

add_executable(my_tests main.cpp)
target_link_libraries(my_tests PRIVATE Cest::Cest)   # or Cest::Mock / Cest::MockStrict
target_compile_features(my_tests PRIVATE cxx_std_20)

enable_testing()
add_test(NAME my_tests COMMAND my_tests)
```

`Cest::Mock` and `Cest::MockStrict` pull in `Cest::Cest` as well; see
[Mocking](#mocking) for what they add. Their compiler options (no inlining,
no control flow guard) are chosen by `find_package(Cest)` for the compiler of
your project, so the package also works with a compiler other than the one it
was installed with.

## Install with CMake

Without a package manager, install the headers and the CMake package with
`cmake --install`, then point `CMAKE_PREFIX_PATH` at the prefix:

```bash
cmake -S <path-to-cest> -B build-cest -DBUILD_TESTS=OFF -DCMAKE_INSTALL_PREFIX=<prefix>
cmake --build build-cest
cmake --install build-cest
cmake -S . -B build -DCMAKE_PREFIX_PATH=<prefix>
```

The package is header-only, so one install serves every build type of the
project that uses it. [`examples/package`](examples/package) is such a
project; CI builds it against `cmake --install` and against the vcpkg port, on
Linux, Windows and macOS.

## Build

```bash
mkdir build && cd build
cmake .. && cmake --build .
./example
```

Or by hand:

```bash
g++ -std=c++20 -O0 -fno-inline -I include examples/example.cpp -o example
./example
```

## Contributing

Contributions are welcome. Please read this section before opening a pull request — it will save both of us a review cycle.

### Coding style

`cest` follows the [LLVM Coding Standards](https://llvm.org/docs/CodingStandards.html) with **one deliberate exception**: `iostream` is allowed. LLVM forbids it for binary-size and static-initialization-order reasons, but a test framework that prints coloured output to a terminal has no realistic alternative, and the `Runner` owns its stream lifetime so the traditional concerns don't apply here. Do not use `iostream` in code paths that aren't reporter output.

Everything else follows LLVM. The points that come up most often in review:

- **Names.** Types, classes, and variables use `PascalCase` (`HookCounters`, `BeforeAllOuter`, `Value`). Functions and methods use `camelCase` (`runSuite`, `mockReturnValue`). Macros are `CEST_UPPER_SNAKE_CASE`. Global variables are prefixed with `G` (`GHooks`). Member variables have no prefix — no `m_`, no trailing underscore.
- **`auto`.** Use `auto` only when the type is either obvious from the right-hand side (iterators, lambda returns, `make_*` factories) or genuinely too verbose to spell. `auto x = 42;` is wrong; `auto it = map.find(key);` is right.
- **Early returns.** Prefer them to nested `if`s. Reduce indentation; keep the happy path at the leftmost column.
- **No exceptions for control flow.** Exceptions are reserved for `AssertionError` and for errors the user should see at the top level. Do not use them to signal "not found" or similar expected conditions.
- **`const` everywhere it applies.** Parameters, locals, methods.
- **Include order.** Corresponding header first, then a blank line, then C++ standard library headers, then third-party, then project headers. Each group alphabetized.
- **Braces.** Attached, LLVM-style: `if (x) {`, not `if (x)\n{`.
- **Line length.** 80 columns. This is not negotiable for new code. Existing code that violates it can be reformatted in the same patch that touches it, but do not submit drive-by reformats.
- **Formatting is enforced by CI.** The `.clang-format` at the repo root is the source of truth, and the `clang-format` job fails if it would change any file. Before committing, run it on what you touched (clang-format 22, `pip install "clang-format~=22.1"`):

    ```bash
    clang-format -i include/**/*.hpp examples/*.cpp tests/*.cpp
    ```

    (`git ls-files '*.hpp' '*.cpp' | xargs clang-format -i` covers everything, including files in other folders.)

When in doubt, read a neighbouring file and match it. If the neighbouring file is wrong, fix it in a dedicated commit, not bundled with a feature.

### Commits and pull requests

- **One logical change per PR.** "Fix hotpatch on ARM64 and also rename three variables and also add a matcher" is three PRs. Reviewers will ask you to split it.
- **Commit messages.** First line is a short imperative summary, 72 columns max, no trailing period. Blank line. Body explains *why*, not *what* — the diff shows what. Wrap at 72 columns.
    ```
    Fix beforeEach ordering in nested suites

    runSuite() was passing effectiveBefore to children instead of
    rebuilding the chain from inherited + s.BeforeEach. This caused
    the inner beforeEach to run twice on deeply nested suites.

    Fixes #42.
    ```
- **Link the issue.** If a PR fixes an open issue, say `Fixes #N` in the commit body so GitHub auto-closes it on merge.
- **Tests are required for behavioural changes.** A bug fix must come with a test that fails before the fix and passes after. A new matcher must come with tests for both the positive and the negated (`.Not()`) form. A new feature must come with at least one usage test in `examples/example.cpp`. A new container matcher must be tested against at least `std::vector`, `std::string`, and one associative container (`std::map` or `std::set`). Document any type-specific caveat (e.g. `std::map` requires a pair, `std::string` element type is `char`) in both the test file and the README.
- **Documentation changes alongside code changes.** If you add a public API, update the README in the same PR. Documentation drift is worse than no documentation.
- **Document every class and function** with a Javadoc-style comment (`/** @brief ... @param ... @return ... */`, or `///` for one line). The API reference is generated from them.
- **The version lives in `CMakeLists.txt`.** `project(Cest VERSION x.y.z)` is the only place to change it, with the `version` of `cmake/vcpkg/ports/cest/vcpkg.json`: `version.hpp` is generated from `cmake/version.hpp.in`, at configure time by CMake and for the single header by `tools/amalgamate.py`. It is installed next to `cest.hpp`.
- **Do not commit the single header.** `single_include/cest/cest.hpp` is generated for releases only and is ignored by git.
- **CI must be green before review.** PRs with a red CI will be ignored until they are green. If CI is flaky (not your fault), comment on the PR and re-run; don't silently push a merge commit.

### What to work on

The [open issues](https://github.com/GuillaumeLaurin/Cest/issues) list what's on the table. If you want to tackle something, open an issue first (or comment on an existing one) saying *what* and *how* you plan to approach it — this avoids two people working on the same feature in parallel. Small, isolated items (new matchers, docstring improvements, build-system cleanups) don't need a prior issue; just open the PR.

Things that will be rejected on sight, no matter how well-written:

- Mass reformats of existing code.
- Renames that don't serve a clear purpose.
- New dependencies. `cest` is header-only and self-contained. It will stay that way.
- Anything that adds a virtual base class or inheritance requirement to the mock module. The "no inheritance" constraint is load-bearing, not incidental.
- Features that duplicate what an external tool already does well (for example, coverage reporting is CMake glue around `llvm-cov`, not a custom collector; see "Code coverage").

### Reporting bugs

Open an issue with:

1. Compiler, version, and OS (`g++ --version`, `clang++ --version`, `cl`).
2. The smallest `TEST_SUITE` that reproduces the problem. Ideally one that fits in a comment.
3. What you expected to see, and what you actually saw. Full output, not a paraphrase.
4. Whether you ran with `NO_COLOR=1` (ANSI escapes in a bug report are hard to read).

A bug report that's missing any of these will get a request for more information before anyone looks at the substance.