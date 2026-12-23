# Cest {#mainpage}

[![CI](https://github.com/GuillaumeLaurin/Cest/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/GuillaumeLaurin/Cest/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/GuillaumeLaurin/Cest?include_prereleases&sort=semver)](https://github.com/GuillaumeLaurin/Cest/releases)
[![Coverage (Clang)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=clang&label=coverage%20%28clang%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (GCC)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=gcc&label=coverage%20%28gcc%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (macOS Clang)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=macos-clang&label=coverage%20%28macOS%20clang%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)
[![Coverage (MSVC)](https://img.shields.io/codecov/c/github/GuillaumeLaurin/Cest/main?flag=msvc&label=coverage%20%28msvc%2C%20lines%29)](https://codecov.io/gh/GuillaumeLaurin/Cest)

A header-only C++20 test library inspired by Jest: `describe` / `it` /
`expect`, lifecycle hooks, property-based tests, benchmarks, snapshots, several
reporters and a two-tier mocking module, **without inheritance**.

```cpp
#define CEST_MAIN
#include "cest.hpp"

TEST_SUITE(Math) {
  cest::describe("addition", [] {
    cest::it("adds two numbers", [] { cest::expect(2 + 2).toBe(4); });
  });
}
```

This is the API reference. For installation, the command line, the CMake
helpers and guides with examples, read the
[README](https://github.com/GuillaumeLaurin/Cest#readme).

## Header layout

| Header | What it gives you |
|---|---|
| `cest.hpp` | Everything to write tests: the core and the fixtures. |
| `mocks.hpp` | The mocking module: `cest::MockFn`, spies, hot-patching, vtable guards. |
| `cest/core.hpp` | `describe`, `it`, the hooks, `expect` and its matchers, the runner and `main()` (with `CEST_MAIN`). |
| `cest/fixture.hpp` | `cest::fixture()`: a fresh value for every test, without inheritance. |
| `cest/property.hpp` | Property-based tests: generators, shrinking, `forAll`. |
| `cest/bench.hpp` | Benchmarks: `bench()` and their statistics. |
| `cest/cli.hpp` | The command line: every option of the test executable. |
| `cest/reporters/` | Console, summary, JUnit, JSON, TAP and GitHub reporters, and the `IReporter` interface to write your own. |
| `cest/mocks/` | The pieces of the mocking module. |
| `cest/utils/` | Building blocks of the runner: test tree, ordering, processes, snapshots, diffs, colors. |
| `cest/macros/` | Compiler detection and attributes. |

## Navigating this reference

Use the **Namespaces**, **Classes** and **Files** tabs above. Everything public
lives in the `cest` namespace. `cest::utils` holds the runner's building
blocks; `cest::detail` is the implementation, not part of the API: its names
may change in any release.

## Where to start reading

* `cest/core.hpp`: `cest::describe`, `cest::it`, `cest::expect` and the
  matchers of `cest::Expectation`.
* `cest/reporters/i_reporter.hpp`: the interface a custom reporter
  implements, and the events it receives.
* `cest/mocks/mock.hpp`: `cest::MockFn` and its expectations.
* `cest/property.hpp`: `cest::forAll` and the generators in `cest::gen`.
