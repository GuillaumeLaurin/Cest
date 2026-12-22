# Cest — Roadmap

A pragmatic plan for turning Cest from a working Jest-style test library into something you'd actually reach for on a real project. Items are grouped by theme, not strict priority — pick whichever unblocks your current pain point first.

## Legend

- 🟢 **Small** — Small effort.
- 🟡 **Medium** — Medium effort.
- 🔴 **Large** — Enormous effort.
- ✅ **Done** — Implemented and shipped.

---

## 1. Test execution control

### 1.1 ✅ Test randomization

> **Done.** `it` blocks, sibling `describe` blocks and hooks of the same kind are shuffled by default. The seed is printed on every run (`Random seed: 12345`), replayed with `--seed=<N>`, and gives the same order on every platform; `--no-random` turns shuffling off. Shipped together with `--failed-first` (failed tests first, backed by `.cest-cache/last-failures.txt`). See the README sections "Random order" and "Running failed tests first".
>
> Making the existing self-tests pass under every seed exposed four tests that relied on their siblings' order. They now check their counters in an `afterAll`.

### 1.2 ✅ `it.skip` / `it.only` and `describe.skip` / `describe.only`

> **Done.** Shipped via #3 (`it.skip` / `describe.skip`) and #4 (`it.only` / `describe.only`). See the README sections "Skipping tests and suites" and "Focusing tests and suites" for the user-facing docs.

### 1.3 ✅ CLI filtering by name

> **Done.** `--filter=<pattern>` (substring) and `-e` / `--regex` (`std::regex_search`), matched against the dotted full path of each test. Excluded tests are counted (`Filtered: N tests excluded`) rather than reported as skipped, the filter is applied before `.only`, and a filter that matches nothing exits with `2`. See the README sections "Filtering tests" and "Exit codes".

### 1.4 ✅ Parameterized tests (`it.each` / `describe.each`)

> **Done** (#58). `it.each<Row>(rows)("name {0}", fn)` registers one test per row, and `describe.each` one describe block per row. Tuple and pair rows are unpacked into the callable with `std::apply`. `{N}` is replaced by the Nth element of the row, printed like values in failure messages. Every row has its own path, so filtering, focus, shuffling and `--failed-first` work per row. Two tests with the same name in one describe, from `it.each` or plain `it`, now print a warning. `.skip` / `.only` on `it.each` are left for later. See the README section "Parameterized tests".

### 1.5 ✅ Test discovery for CTest and IDEs

> **Done** (#57). `--list-tests` (text or `=json`) prints the tests that would run, after `--filter`, `.only` and `.skip`, without running anything. `--exact=<path>` runs one test by its full path, with no pattern escaping. `cest_discover_tests(target)` registers one CTest test per `it`, after the build or when ctest starts (`DISCOVERY_MODE PRE_TEST`), and skipped tests are registered as disabled. Cest's own unit, mock and spy tests use it. On Windows, `CEST_MAIN` binaries read their arguments in UTF-8, so non-ASCII test names match. See the README sections "Listing tests" and "CTest and IDE integration".
>
> Running each test in its own process exposed four self-tests whose `afterAll` expected every test of their suite to have run. They now compare against the number of tests that actually ran.

### 1.6 ✅ Crash reporting and process isolation

> **Done** (#61). A crash is now reported instead of ending the run silently: signal handlers on POSIX (`SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, `SIGBUS`, on an alternate stack), and an unhandled-exception filter and an `abort()` handler on Windows.
>
> - **Report:** Cest prints the running test or hook, reports it as failed, closes the open suites so the reporters finish (JUnit writes the crashed test as `<error type="Crash">`), records it in the failure cache, and exits with the new code `4`. The reporters get a new `onTestCrash` event, which by default calls `onTestFail`.
> - **`--isolate`:** runs each test in a child process, re-executing the binary with `--exact=<path>`. A crash fails that test only, and the child's output is shown under the failure. `beforeAll` / `afterAll` run in each child.
>
> See the README section "Crashes and `--isolate`".

This is the base of 1.7, 1.9 and 2.5.

### 1.7 ✅ Per-test timeouts

> **Done** (#62). `it(name, fn, {.Timeout = 500ms})`, `cest::setTimeout(2s)` in a `describe`, and `--timeout=<ms>`. The most specific one wins. A watchdog thread reports a test that runs past its limit by name (`timed out after 500 ms`), lets the reporters finish, and ends the process with exit code `4`. With `--isolate`, only the child ends and the run goes on. The limit covers the test and its `beforeEach` / `afterEach`. See the README section "Timeouts".

### 1.8 ✅ Sharding

> **Done** (#64). `--shard=<index>/<total>`, or `CEST_SHARD_INDEX` / `CEST_TOTAL_SHARDS`, runs the tests whose path hashes (FNV-1a, 64 bits) to that shard. A test stays on its shard when others are added. Sharding is applied after the filter and before ordering and focus. The other shards' tests are counted as filtered. An empty shard exits with `0` and says so, and invalid values exit with `2`. A CTest scenario checks that shards are disjoint, that their union is the full run, and that the flag and the variables agree. See the README section "Sharding".

### 1.9 ✅ Parallel execution

> **Done** (#65). `-j <n>` / `--jobs=<n>` (`0` = one per hardware thread) runs the tests in worker processes, chunks of consecutive tests read on stdin. The parent keeps the reporters and shows the results in the order of a sequential run. A crash or a timeout fails its test only, and the worker's remaining tests go to a new worker. `beforeAll` / `afterAll` run once per chunk. See the README section "Parallel execution".

---

## 2. Matchers

### 2.1 ✅ Full Jest matcher parity

> **Done.** Shipped across multiple PRs:
>
> - **Equality and identity**: `toStrictEqual` (#6), `toMatchObject` (#7).
> - **Numbers**: `toBeCloseTo`, `toBeNaN`, `toBeFinite`, `toBeInfinite`, `toBeGreaterThanOrEqual`, `toBeLessThanOrEqual` (#8).
> - **Strings**: `toMatch`, `toStartWith`, `toEndWith` (#9).
> - **Containers**: `toHaveLength` (#10), `toContainEqual`, `toBeEmpty` (#11).
> - **Exceptions**: `toThrowMessage` (#12); `toThrowType<E>()` was already present and is now documented.
>
> All new matchers compose with `.Not()`. See the README "Matchers" section for the full reference.

### 2.2 ✅ Custom matchers

> **Done.** Shipped via #13. Users can register their own matchers with the `CEST_MATCHER(Name, Type, Predicate, Description)` macro. See the README "Custom matchers" section.

### 2.3 ✅ Custom value printers

> **Done** (#68). Values are printed by a `cest::Printer<T>` specialisation, then a `std::formatter<T>` (for classes and enums, when `<format>` is available), then `operator<<`. The printer is used for messages, diffs, container elements, mock call lists (which now list the recorded arguments, `[2 call(s): (1, "a"), (2, "b")]`) and `it.each` names. Strings are quoted and escaped in messages, chars are in single quotes, and `bool` prints `true` / `false` instead of `1` / `0`. See the README section "Printing values".

### 2.4 ✅ Custom matchers with arguments

> **Done** (#69). `CEST_MATCHER_ARGS(toBeWithin, int, (int low, int high), predicate, description)` gives `expect(5).toBeWithin(1, 10)`. The arguments are converted to the parameter types, stored, and passed to the predicate after the value. Matchers with and without arguments stack on the same type. A failure prints the arguments like values, followed by the description: `expect(42).toBeWithin(1, 10)` then `value within range`. See the README section "Matchers with arguments".

### 2.5 ✅ Death tests

> **Done** (#63). `toAbort()`, `toExit(code)` and `toExitWithOutput(code, text)` on `expect(Void(...))`, with `.Not()`. The callable runs in a child process: `fork()` on POSIX, and on Windows the test binary again, running that test up to that expectation. The failure message says how the callable ended and what it printed. See the README section "Death tests".

### 2.6 ✅ Snapshot testing

> **Done** (#70).
> - `expect(value).toMatchSnapshot()` and `toMatchSnapshot("name")` store the value's text in `__snapshots__/<file>.snap` (or `--snapshot-dir`), keyed by test path and number or name.
> - The first run writes the snapshot; later runs compare against it and show both texts.
> - `-u` rewrites mismatches and removes obsolete snapshots, and `--ci` fails on a missing snapshot.
> - The `Snapshots:` line counts written, passed, failed, updated, obsolete and removed snapshots.
> - `-j` and `--isolate` children report their snapshots to the parent.
>
> See the README section "Snapshot testing".

---

## 3. Mocking enhancements

### 3.1 ✅ Hot-patch on Windows

> **Done.** Windows is now a first-class target for `cest::hotpatch`, alongside Linux and macOS, on both x86_64 and ARM64. The implementation:
>
> - Uses `VirtualProtect` (`PAGE_EXECUTE_READWRITE` during the patch, restored to `PAGE_EXECUTE_READ` after).
> - Reuses the same x86_64 (`movabs rax, imm64; jmp rax`) and AArch64 (`ldr x16, #8; br x16; <addr>`) encodings as the POSIX path.
> - Calls `FlushInstructionCache(GetCurrentProcess(), addr, size)` unconditionally on Windows.
> - Documents and enforces the build-time requirements (`/INCREMENTAL:NO`, `/guard:cf-` / `/GUARD:NO`, inlining control) via the new `Cest::Mock` and `Cest::MockStrict` CMake facets — users get the right flags automatically by linking the appropriate target.
>
> Two facets are exported so users can choose their trade-off:
>
> - `Cest::Mock` — disables inlining globally (`/Ob0` / `-fno-inline`) so no annotations are required on hot-patchable functions.
> - `Cest::MockStrict` — keeps inlining; users must annotate hot-patchable functions with `CEST_MOCKABLE`.
>
> A `hotpatchMethod()` overload was also added for non-virtual member functions. See the README "Tier B: `hotpatch()`" section for the full user-facing docs.

### 3.2 ✅ Per-instance mocking of virtual methods (`VTableGuard`)

> **Done** (#71). `VTableGuard::forInstance(instance, &Class::method, &replacement)` copies the instance's virtual table to the heap, replaces one slot in the copy, and points the instance's vptr at it. Other instances are unaffected, and the vptr is restored when the guard is destroyed. `VTableGuard::forClass` replaces the slot in the class's own table. Slots are read from the member pointer on the Itanium ABI. With the MSVC ABI, `forInstanceSlot` / `forClassSlot` take the slot explicitly. No code is modified, so it works in every build configuration and on macOS. See the README section "Virtual methods: VTableGuard".

### 3.3 ✅ Spy on existing callables

> **Done.** `spy()` in `cest/mocks/spy.hpp`; see the README section "Spying on an existing callable".

`MockFn` was a standalone mock. `spy()` is the `spyOn` equivalent that wraps an existing `std::function` or lambda, forwards calls to it, *and* records them.

```cpp
auto real = [](int a, int b) { return a + b; };
auto spied = spy(real);
spied(1, 2);  // returns 3, also records the call
expect(spied).toHaveBeenCalledWith(1, 2);
```

Useful when the production code passes you a functor and you just want to observe it without reimplementing behavior.

### 3.4 ✅ Call-order assertions across mocks

> **Done.** `CallOrder` and `toHaveCalledInOrder` in `cest/mocks/`; see the README section "Asserting call order across mocks".

Jest has `mock.calls` per mock but lacks cross-mock ordering out of the box. Add a global call log (opt-in) so users can assert "`sendEmail` was called before `logAudit`".

```cpp
CallOrder order;
MockFn<void(std::string)> sendEmail{order};
MockFn<void(std::string)> logAudit{order};
// ... system under test runs ...
expect(order).toHaveCalledInOrder(sendEmail, logAudit);
```

### 3.5 ✅ Argument matchers

> **Done** (#66). `cest::anything()`, `cest::any<T>()` and `cest::that<T>(predicate[, description])` stand for one argument of `toHaveBeenCalledWith`, next to literal arguments that are still compared with `==`. They work with `MockFn` and `spy()`, positive and negated. A failure now prints the expected arguments, matchers by their description (`any<std::string>`, `that(<description>)`), followed by the calls received. See the README section "Argument matchers".

### 3.6 ✅ Last and Nth call assertions

> **Done** (#67). `toHaveBeenLastCalledWith(...)` and `toHaveBeenNthCalledWith(n, ...)` (1-based, like Jest) check one call, for mocks and spies. They take literal arguments and the argument matchers of #66, and work with `.Not()`. A failure names the call that was checked (`received: call 1 (1) of 2`), or says how many calls there were (`received: only 1 call(s)`, `received: no calls`).

### 4.1 ✅ JUnit XML reporter

> **Done.** Shipped with the `IReporter` interface (#17), per-test timing (#18) and the JUnit reporter (#19). See the README sections "Command line" and "Reporters" for the flags, the XML layout and "Writing a custom reporter".
>
> - `--reporter=junit --output=results.xml`, and several reporters at once: `--reporter=console --reporter=junit:results.xml`.
> - Nested `describe` blocks are flattened into dotted names (`lifecycle hooks.nested suite.wraps outer hooks`); one `<testsuite>` per `TEST_SUITE` file.
> - Names and messages are XML-escaped; hook errors are reported as `<error>`.
> - The CI `junit-report` job runs the self-test with `--reporter=junit` and uploads the XML as an artifact.
>
> The CI job now also validates the report against `.github/schemas/junit.xsd` and annotates failures on the pull request (`mikepenz/action-junit-report`). Not done: an end-to-end check that GitHub annotates a deliberately failing pull request. That needs a real CI run.

### 4.2 ✅ Per-test timing

> **Done.** Every test shows its duration in the console reporter, measured around the test body and its `beforeEach` / `afterEach` hooks: `(12 ms)`, or `(<1 ms)`. `--slow-threshold=<ms>` prints the duration of slower tests in yellow.

### 4.3 ✅ Exit codes and summary line

> **Done.** Exit codes `0` (passed), `1` (a test failed), `2` (bad command line, or `--filter` matched nothing) and `3` (a `beforeAll` / `afterAll` threw and no test failed). `--summary-only` prints `PASS 42 FAIL 0 SKIP 3 DURATION 1.400s`.
>
> A throwing hook does not abort the run, so code `3` means "a hook threw", not "the run was aborted".

### 4.4 🟡 File and line of failing assertions

Failure messages say what failed but not where. `expect()` captures its call site with a defaulted `std::source_location` parameter, and the console and JUnit reporters print `at <file>:<line>`. Tracked in #56.

---

## 5. Code coverage

### 5.0 ✅ Unit test coverage reporting

> **Done.** `CEST_ENABLE_COVERAGE`, `cest_add_coverage_target()` (`cmake/Modules/CestCoverage.cmake`) and a `coverage` CI job that uploads the LCOV file and HTML report as an artifact. See the README section "Code coverage". Not done: publishing to Codecov (needs a repository token), MSVC (documented as unsupported natively; use Clang-CL).

Know which lines, branches, and functions are actually exercised by the test suite. Essential for any codebase that wants to claim it's tested — and a natural CI artifact alongside the JUnit reporter from 4.1.

**Don't reinvent the instrumentation.** Modern compilers already emit coverage data; Cest's job is to integrate cleanly with that pipeline, not to build a parallel one.

- **Clang / GCC**: `-fprofile-instr-generate -fcoverage-mapping` (Clang) or `--coverage` (GCC). Running the test binary drops a `.profraw` / `.gcda` file per translation unit.
- **MSVC**: native coverage via `/fsanitize-coverage=inline-8bit-counters` or the Visual Studio `VSInstr` tooling — more painful, usually easier to route Windows CI through Clang-CL.
- **Post-processing**: `llvm-cov` or `lcov` + `genhtml` produces human-readable HTML reports; `llvm-cov export -format=lcov` or `gcovr --cobertura` produces the XML formats that Codecov, Coveralls, and SonarQube consume.

**What Cest should provide:**

- A `cmake` option `CEST_ENABLE_COVERAGE=ON` that adds the right compile/link flags for the detected compiler. One-liner for users, same behavior across Clang and GCC.
- A `cest_add_coverage_target(target_name)` CMake helper that wires up a `coverage` custom target running the tests and producing `coverage.lcov` + an HTML report in `build/coverage/`.
- **Exclude the test files themselves and the Cest headers from coverage.** Otherwise the report gets polluted by 100%-covered framework code and fixture boilerplate, which drowns out the actual signal. Use `lcov --remove` patterns or `llvm-cov`'s `-ignore-filename-regex`.
- Document the minimum meaningful metric: **line coverage is a floor, not a target**. Branch coverage catches more bugs; mutation testing (a future item, not on this roadmap) catches even more. A suite at 95% line coverage with no branch coverage is lying to you.

**What Cest should NOT do.** Don't embed a coverage collector inside the framework. Don't try to parse `.gcov` output and print per-test coverage deltas. Don't build a custom HTML reporter. Every one of those has a mature external tool; Cest's value is the ergonomic CMake glue, nothing more.

**CI integration.** Once 4.1 (JUnit) and 5.0 are both done, a typical GitHub Actions job looks like:

```yaml
- run: cmake -B build -DCEST_ENABLE_COVERAGE=ON
- run: cmake --build build
- run: ./build/cest_example --reporter=junit:results.xml
- run: cmake --build build --target coverage
- uses: codecov/codecov-action@v4
  with: { file: build/coverage/coverage.lcov }
```

That's the whole user experience. If anything is more complicated than that, the integration is wrong.

---

## 6. Ergonomics

### 6.1 ✅ Better assertion diffs

> **Done.** Long strings get a positioned diff (caret, or first differing line for multi-line text), containers name the first mismatching index/key, and printed values are truncated with `… (N more)`. See the README section "Readable failure diffs" and `cest/utils/diff.hpp`.

### 6.2 ✅ Fixture helper

> **Done.** `fixture<T>(factory, teardown)` in `cest/fixture.hpp` (included by `cest.hpp`). See the README section "Fixtures". Capture the handle by value in `it` lambdas.

### 6.3 ✅ Stable `TEST_SUITE` names

> **Done.** Internal symbols are numbered with `__COUNTER__` (two suites on one line, or generated by one macro, no longer collide), the name is kept in the registration object, and reusing a name within one file prints a warning when the run starts. The name cannot become part of the identifier itself because suite names are string literals.

## 7. Distribution

### 7.1 ✅ Optional tabulate dependency

> **Done** (#59). `tabulate` only draws the bordered summary of `ConsoleReporter(true)`. It is now optional everywhere: the `CEST_WITH_TABULATE` CMake option is `ON` when tabulate is found, the vcpkg port has a `table` feature, and without CMake defining `CEST_WITH_TABULATE` turns it on. Without it, the table falls back to the Jest-style summary. A CI job builds and tests Cest with no tabulate installed. Before this change, the table code was behind a macro that nothing defined, so even with tabulate the table was never drawn.

### 7.2 ✅ Single header and FetchContent

> **Done** (#60). `tools/amalgamate.py` generates `single_include/cest/cest.hpp`: version, core, reporters, fixtures and mocks in one file, with only standard and platform includes left. It compiles on its own with `-std=c++20`, with and without `CEST_MAIN`. A self-test target builds against it alone on every CI platform. A CI job fails when the committed copy is out of date, and also builds `examples/fetchcontent`. A release workflow attaches the header to every GitHub release. See the README section "Try it in one minute".

---

## Ordering

Sections 1 to 6 as first planned are done, except 3.2. The next priorities, by how much they help someone adopting Cest:

1. **4.4 File and line in failures** — the most visible gap; every other framework has it.
2. **1.5 Test discovery** — CTest and IDE integration are what make people choose a framework; `--exact` is also reused by 1.6.
3. **1.4 `it.each`** — table-driven tests, a Jest signature feature.
4. **7.1 / 7.2 Distribution** — an optional dependency, then a single header and `FetchContent`.
5. **2.3 Printers, then 3.5 / 3.6 mock assertions and 2.4 matchers with arguments** — small to medium items that remove daily friction.
6. **1.6 Crash reporting and isolation**, then **1.7 timeouts**, **2.5 death tests** and **1.9 parallel execution**, which build on it; **1.8 sharding** can go at any time.
7. **2.6 Snapshots** — the largest item, after 2.3.
8. **3.2 `VTableGuard`** — small, completes the mocking story for virtual methods.
