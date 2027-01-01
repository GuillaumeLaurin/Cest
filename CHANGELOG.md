# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project follows [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [1.1.1] - 2027-01-01

Bug fixes in the runner, the matchers and the mocks.

### Changed

- `cest/core.hpp` is split into focused headers under `cest/core/` and
  `cest/macros/`. Including `cest/core.hpp` (or `cest.hpp`) still brings
  everything; the headers under `cest/core/` are internal.

### Fixed

- `describe.only` now runs the tests of its nested `describe` blocks. They
  were silently ignored, so a run may now report failures it was hiding.
- An `it.only` directly inside a `describe.only` no longer runs the other
  tests beside it.
- A test or hook that calls `std::exit` or `std::quick_exit` no longer ends
  the run with its own exit code, which could be 0. It is reported like a
  crash, and the run exits with 4.
- `toBe` and `toEqual` compare floating-point values of different types, and
  `long double`, correctly. Equal values could be reported as different, and
  the comparison could read out of bounds.
- Matchers compare signed and unsigned integers by value, without a
  `-Wsign-compare` warning: `expect(-1).toBeLessThan(1u)` passes. A test that
  relied on the conversion now fails: compare `find()` with
  `std::string::npos`, not `-1`.
- `it`, `describe`, the hooks, `setTags` and `setTimeout` fail the test or
  hook that calls them while the tests run. They were ignored, and a
  `describe` there could crash the run.
- `toStrictEqual` and `toContainEqual` compare unordered containers in any
  order. Two equal `std::unordered_set` could be reported as different. When
  two unordered containers differ, the message names the missing or unexpected
  element, or the key, instead of an index.
- The guards of `hotpatch`, `hotpatchMethod` and `VTableGuard` can be
  reassigned, and destroyed in any order. The function could stay patched for
  good, or the object could keep a pointer to a freed table.
- The compiler warns when the guard returned by `hotpatch` or
  `hotpatchMethod` is not stored: the patch was removed at once, silently.
- A mock can be cleared or reset during one of its calls, by its own
  implementation or by another thread. The result of that call was written out
  of bounds; it is now dropped.
- `MockFn` and `spy` pass the arguments of the caller to the implementation,
  not copies of them. A derived object passed as a `const Base &` was sliced,
  and a mock with a non-const reference parameter did not compile.
- The CMake options (`BUILD_TESTS`, `STRICT_MODE`, ...) show their
  description in `cmake-gui`, `ccmake` and the feature summary, instead of
  only their default value.
- The `PartialType` examples of the README compile.

## [1.1.0] - 2026-12-23

Fixes for the platforms the vcpkg port supports beyond 64-bit Linux, macOS
and Windows, found by new CI jobs.

### Added

- `VTableGuard` takes the replacement as a template argument:
  `forInstance<&fake>(instance, &Class::method)`, and the same for
  `forInstanceSlot`, `forClass` and `forClassSlot`. The table then gets a
  member function that calls the replacement, so it follows the member
  calling convention on every ABI.
- CI jobs on Windows x86 (MSVC), Linux x86 (GCC `-m32`) and FreeBSD (Clang),
  each running the whole test suite.

### Changed

- On 32-bit Windows, the `VTableGuard` forms that take the replacement as an
  argument no longer compile, with a message pointing to the template form:
  they put a free function in the table, which `__thiscall` methods cannot
  call.
- The hot-patch tests are built on every platform and run on 64-bit Linux
  and Windows only, where hot-patching works.

### Fixed

- `VTableGuard` crashed on 32-bit Windows; the template form works there.
- `VTableGuard` can replace a method that returns a class by value on MSVC,
  with the template form.
- `mocks.hpp` did not compile on platforms without hot-patching, such as
  FreeBSD (`hotpatchMethod()` used internals that only exist where
  hot-patching works).
- `hotpatch()` reports an unsupported architecture as such, instead of
  "VirtualProtect RWX failed" or "mprotect RWX failed".
- `Cest::Cest` links `Threads::Threads` (and the installed package finds
  it): timeouts, asynchronous tests and `-j` workers use threads, which do
  not link without `-pthread` on FreeBSD.
- On FreeBSD, Cest finds its own executable with `sysctl` (there is no
  `/proc` by default), so `--isolate`, `-j`, timeouts and death tests can
  start child processes.
- The root `vcpkg.json` said 0.9.0; it follows the project version.

## [1.0.0] - 2026-12-23

The first stable release. From here on, the public API (everything outside
`cest::detail`, documented in the [API reference](https://guillaumelaurin.github.io/Cest/))
changes only in a backward-compatible way until 2.0.0.

### Added

#### Tests and suites

- `it.skip` and `describe.skip`; `it.only` and `describe.only`, with Jest's
  focus rules.
- `it.todo` for a planned test, and `it.failing` for a test expected to fail.
- Parameterized tests: `it.each` and `describe.each`, with `{0}`, `{1}`, ...
  in the names.
- Typed tests: `it.forTypes` and `describe.forTypes`.
- Property-based testing: `cest::forAll`, the `cest::gen` generators
  (`inRange`, `elements`, `oneOf`, `tuple`, `build`, `vectorOf`, `string`,
  `optional`, `map`, `filter`, ...), `cest::Arbitrary` for your own types,
  and integrated shrinking to a minimal counterexample.
- Asynchronous tests: a test that takes a `cest::Done` ends when `done()` is
  called, from any thread; `resolves`, `resolvesTo`, `resolvesToSatisfy` and
  `rejectsWith` for futures.
- `cest::fixture<T>()`: a value created fresh for every test, without
  inheritance.
- Global setup and teardown: `CEST_GLOBAL_SETUP`, `CEST_GLOBAL_TEARDOWN`,
  `CEST_GLOBAL_FIXTURE` and `cest::globalFixture<T>()`.
- Test options: `it(name, fn, {.Timeout, .Retries, .Tags, .DetectLeaks})`;
  `cest::setTimeout` and `cest::setTags` for a whole describe.
- Micro-benchmarks: `cest::bench` with warm-up, adaptive iterations and
  statistics, run with `--benchmark`.
- Per-test memory leak detection with `CEST_LEAK_DETECTION` and
  `--detect-leaks`.

#### Matchers

- Numbers: `toBeGreaterThanOrEqual`, `toBeLessThanOrEqual`, `toBeCloseTo`,
  `toBeNaN`, `toBeFinite`, `toBeInfinite`.
- Floating-point tolerances: `toBeWithinAbsolute`, `toBeWithinRelative` and
  `toBeWithinUlps`, on values and element by element on containers.
- Strings: `toMatch` (substring or `cest::Regex`), `toStartWith`,
  `toEndWith`.
- Containers: `toContainEqual`, `toHaveLength`, `toBeEmpty`.
- `toStrictEqual` (same type and value) and `toMatchObject` with
  `cest::PartialType`.
- `toThrowMessage` for an exception's message.
- Death tests: `toAbort`, `toExit` and `toExitWithOutput`, run in a child
  process.
- Snapshot testing: `toMatchSnapshot`, `-u` / `--update-snapshots`, `--ci`
  and `--snapshot-dir`.
- Custom matchers: `CEST_MATCHER`, and `CEST_MATCHER_ARGS` for matchers with
  arguments; any number of them per type.
- Soft assertions: `cest::softExpect` and `cest::soft`.
- Context in failures: `cest::Info` and `CEST_CAPTURE`.

#### Mocks

- `cest::spy()` to record the calls of an existing callable.
- `cest::CallOrder` and `toHaveCalledInOrder`.
- Argument matchers: `cest::any<T>()`, `cest::anything()`,
  `cest::that<T>(predicate)`.
- `toHaveBeenLastCalledWith` and `toHaveBeenNthCalledWith`.
- `mockImplementationOnce`, `mockThrow` and `mockThrowOnce`; `toHaveReturned`,
  `toHaveReturnedTimes`, `toHaveReturnedWith` and `toHaveLastReturnedWith`;
  strict mocks with `MockFn::strict()`.
- `cest::VTableGuard` to replace a virtual method for one instance or a whole
  class.
- Hot-patching on Windows (x86-64 and ARM64), and the `Cest::Mock` /
  `Cest::MockStrict` CMake targets.

#### Running tests

- A command line: `--filter` (substring or `-e` regex), `--exact`,
  `--exclude`, `--tag` and `--exclude-tag`, `--list-tests[=json]`,
  `--summary-only`, documented exit codes, and `--help`.
- Random test order with a reported `--seed`, and `--no-random`.
- `--failed-first` and `--failed-first-only`, with a failure cache.
- `--shard=<index>/<total>` to split a run across machines.
- `--isolate` to run each test in its own process, and crash reports
  (signals, Windows exceptions) without it.
- `-j` / `--jobs` to run the tests in worker processes.
- Timeouts per test, per describe and `--timeout`.
- `--bail`, `--repeat` and `--retries` (a test that passes when retried is
  reported as flaky).
- `--slowest` lists the slowest tests and `beforeAll` / `afterAll` hooks;
  `--slow-threshold` highlights slow tests.
- Every test registered with CTest (`cest_discover_tests`), with its tags as
  labels.

#### Reporters

- `--reporter=<kind>[:<path>]`, repeatable: `console`, `junit`, `github`
  (Actions annotations), `json` and `tap`; `IReporter` for your own.
- Per-test durations, and the file and line of a failing assertion.
- Readable failures: where long strings and containers differ, values printed
  with `cest::Printer`, `std::formatter` or `operator<<`, and strings quoted.

#### Build and distribution

- A single header, `cest.hpp`, attached to each release.
- FetchContent, installed CMake package and vcpkg port.
- The `tabulate` dependency is optional (`CEST_WITH_TABULATE`).
- The API reference, generated with Doxygen and published on GitHub Pages
  for each release.
- `version.hpp` is generated from the version given to `project()` in
  `CMakeLists.txt`.
- CI on Linux, macOS and Windows with GCC, Clang and MSVC; coverage gates
  (90% of lines, 90% of branches with Clang, 80% with GCC); coverage and test
  results sent to Codecov on releases.

### Changed

- `toBe`, `toEqual`, `toStrictEqual` and `toContain` compare C strings
  (`char *`, `const char *`) by content, not by address.
- `expect()` no longer copies its argument: an lvalue is referred to for the
  expression, an rvalue is moved in. `expect(std::unique_ptr)` compiles.
- `Cest::Cest` only requires C++20. The strict settings (`UNICODE`,
  `-Werror`, `/WX`, `/guard:cf`, ...) apply to Cest's own targets, or to
  yours with `-DSTRICT_MODE=ON`.
- Several `CEST_MATCHER`s can extend one type; define them before the first
  `expect()` on it in a translation unit.
- `it` and hooks written directly in a `TEST_SUITE` belong to that file's
  suite, not to every file.
- `TEST_SUITE` symbols are numbered with `__COUNTER__`, so two suites on one
  line no longer collide, and a suite name reused in one file is reported.
- Include guards are named `CEST_<PATH>_HPP`.

### Removed

- `cest/utils/math.hpp`, which nothing used (`toBeWithinUlps` uses
  `cest/utils/float_compare.hpp`).

### Fixed

- The documentation no longer says that `hotpatch()` works on macOS: the
  system does not let a program make its own code writable, so it fails
  there. `MockFn` and `VTableGuard` work on every platform.
- `<windows.h>` no longer leaks `min` / `max` and other macros into test
  files.
- `TEST_SUITE` under Clang 21+ with `-pedantic-errors`.
- The installed CMake package and the vcpkg port, now tested in CI.
- `tabulate` is detected on the include path when nothing says otherwise.
- Shrinking goes on past the values a `filter` rejects.
- An MSVC warning on `getenv` in the ordering helpers.

## [0.1.0] - 2026-04-14

First preview.

### Added

- `TEST_SUITE`, `describe` and `it`; `beforeAll`, `afterAll`, `beforeEach`
  and `afterEach`.
- `expect()` with `toBe`, `toEqual`, `toBeTruthy`, `toBeFalsy`,
  `toBeGreaterThan`, `toBeLessThan`, `toContain`, `toThrow` and
  `toThrowType`, and `.Not()`.
- `MockFn<Sig>` with `mockImplementation`, `mockReturnValue`,
  `mockReturnValueOnce`, `mockReset`, `mockClear`, `toHaveBeenCalled`,
  `toHaveBeenCalledTimes` and `toHaveBeenCalledWith`.
- `cest::hotpatch()` on Linux.
- Jest-style console output.
- A modular CMake build.

[Unreleased]: https://github.com/GuillaumeLaurin/Cest/compare/v1.1.1...HEAD
[1.1.1]: https://github.com/GuillaumeLaurin/Cest/compare/v1.1.0...v1.1.1
[1.1.0]: https://github.com/GuillaumeLaurin/Cest/compare/v1.0.0...v1.1.0
[1.0.0]: https://github.com/GuillaumeLaurin/Cest/compare/v0.1.0...v1.0.0
[0.1.0]: https://github.com/GuillaumeLaurin/Cest/releases/tag/v0.1.0
