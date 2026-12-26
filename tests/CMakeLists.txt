# tests/CMakeLists.txt

# Build the self-tests with the project's strict settings (see STRICT_MODE).
link_libraries(${Cest_ns}::${CommonConfig_target})

add_executable(cest_tests
    main.cpp
    test_core.cpp
    test_custom.cpp
    test_fixture.cpp
    test_diff.cpp
    test_reporters.cpp
    test_ordering.cpp
    test_location.cpp
    test_arg_matchers.cpp
    test_nth_called.cpp
    test_each.cpp
    test_discovery.cpp
    test_printers.cpp
    test_matcher_args.cpp
    test_sharding.cpp
    test_isolation.cpp
    test_death.cpp
    test_snapshot.cpp
    test_soft.cpp
    test_info.cpp
    test_record_reporters.cpp
    test_typed.cpp
    test_async.cpp
    test_global.cpp
    test_property.cpp
    test_edge_cases.cpp
    test_bench.cpp
    test_float_tolerance.cpp
    test_version.cpp
)
target_link_libraries(cest_tests PRIVATE Cest::Cest)
target_compile_definitions(cest_tests PRIVATE
  CEST_TEST_PROJECT_VERSION="${PROJECT_VERSION}")

add_executable(cest_runner_cli_fixture test_runner_cli.cpp)
target_link_libraries(cest_runner_cli_fixture PRIVATE Cest::Cest)

add_executable(cest_runner_order_fixture test_runner_order.cpp)
target_link_libraries(cest_runner_order_fixture PRIVATE Cest::Cest)

add_executable(cest_focus_tests test_focus.cpp)
target_link_libraries(cest_focus_tests PRIVATE Cest::Cest)

add_executable(cest_mock_tests test_mock.cpp test_mock_returns.cpp)
target_link_libraries(cest_mock_tests PRIVATE Cest::Mock)

# VTableGuard edits virtual tables, not code, so it runs everywhere and in
# every configuration.
add_executable(cest_vtable_guard_tests test_vtable_guard.cpp)
target_link_libraries(cest_vtable_guard_tests PRIVATE Cest::Mock)
add_test(NAME cest_vtable_guard_tests
         COMMAND cest_vtable_guard_tests --no-cache)

# Hot-patch tests are built everywhere, so that the hot-patching headers are
# known to compile on every platform, but only run where hot-patching works:
# Linux and Windows, on x86_64 and ARM64. Elsewhere hotpatch() throws:
# - macOS: blocked by W^X enforcement on the __TEXT segment.
# - other systems (FreeBSD, ...) and 32-bit targets: not implemented.
# - Release builds: optimizer can bypass patches (constant propagation,
#   IPA cloning) even with CEST_MOCKABLE on MSVC (no equivalent of GCC's
#   noipa available).
add_executable(cest_hotpatch_tests test_hotpatch.cpp)
target_link_libraries(cest_hotpatch_tests PRIVATE Cest::Mock)

add_executable(cest_strict_hotpatch_tests test_strict_hotpatch.cpp)
target_link_libraries(cest_strict_hotpatch_tests PRIVATE Cest::MockStrict)

if((CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32) AND CMAKE_SIZEOF_VOID_P EQUAL 8)
  add_test(NAME cest_hotpatch_tests
           COMMAND cest_hotpatch_tests --no-cache
           CONFIGURATIONS Debug)
  add_test(NAME cest_strict_hotpatch_tests
           COMMAND cest_strict_hotpatch_tests --no-cache
           CONFIGURATIONS Debug)
endif()

# One CTest test per `it` (see cest_discover_tests), so `ctest -N` lists them
# and `ctest -R` runs one.
cest_discover_tests(cest_tests TEST_PREFIX "unit: ")
# And once as a whole, for what only shows when every test runs in one process
# (registration order, hooks around a whole suite).
add_test(NAME cest_tests COMMAND cest_tests --no-cache)
add_test(NAME cest_focus_tests  COMMAND cest_focus_tests --no-cache)
cest_discover_tests(cest_mock_tests TEST_PREFIX "mock: ")

add_executable(cest_spy_tests test_spy.cpp)
target_link_libraries(cest_spy_tests PRIVATE Cest::Cest)
cest_discover_tests(cest_spy_tests TEST_PREFIX "spy: ")

# Reusing a TEST_SUITE name in one file is reported on stderr.
add_executable(cest_duplicate_suite_tests test_duplicate_suite.cpp)
target_link_libraries(cest_duplicate_suite_tests PRIVATE Cest::Cest)
add_test(NAME cest_duplicate_suite_warning
         COMMAND cest_duplicate_suite_tests)
set_tests_properties(cest_duplicate_suite_warning PROPERTIES
  PASS_REGULAR_EXPRESSION "warning: TEST_SUITE.+twice.+ is defined more than once")

# Command-line behaviour and exit codes (see README, "Exit codes").
# cest_runner_cli_fixture is not a test itself: CheckExitCode.cmake runs it
# with different arguments and checks the exit code and the output.
function(cest_add_exit_code_test name fixture expected regex)
  add_test(NAME ${name}
           COMMAND ${CMAKE_COMMAND}
                   -DEXE=$<TARGET_FILE:${fixture}>
                   -DEXPECTED=${expected}
                   "-DOUTPUT_REGEX=${regex}"
                   "-DARGS=--no-cache;${ARGN}"
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckExitCode.cmake)
endfunction()

# An ignored test cannot fail, so check how many tests focus mode ran.
cest_add_exit_code_test(cest_focus_count cest_focus_tests 0
                        "Tests: +10 passed, 10 total")

function(cest_add_cli_test name expected regex)
  cest_add_exit_code_test(cli_${name} cest_runner_cli_fixture
                          ${expected} "${regex}" ${ARGN})
endfunction()

cest_add_cli_test(filter_substring    0 "Filtered: +[0-9]+ tests excluded" --filter=pass)
cest_add_cli_test(filter_path         0 "1 passed"                         --filter=pass.first)
cest_add_cli_test(filter_regex        0 "Tests: +1 skipped, 2 passed"      "--filter=^pass[.](first|second|skipped)$;--regex")
cest_add_cli_test(filter_regex_short  0 "2 passed"                         "-e;--filter=pass[.](first|second)")
cest_add_cli_test(filter_no_match     2 "Filtered: +[0-9]+ tests excluded" --filter=does-not-exist)
cest_add_cli_test(filter_bad_regex    2 "invalid regular expression"       "--filter=(unclosed;-e")
cest_add_cli_test(exit_failed_test    1 "1 failed"                         --filter=fail)
cest_add_cli_test(exit_hook_threw     3 "afterAll threw"                   --filter=hook)
cest_add_cli_test(exit_bad_option     2 "unknown option"                   --no-such-option)
cest_add_cli_test(filter_before_focus 0 "2 passed"                         --filter=pass)
cest_add_cli_test(focus_without_filter 0 "Focus mode activated"            "")
cest_add_cli_test(summary_only        0 "PASS 2 FAIL 0 SKIP 1 DURATION [0-9.]+s" "--summary-only;--filter=pass")
cest_add_cli_test(summary_only_fail   1 "PASS 0 FAIL 1 SKIP 0 DURATION"    "--summary-only;--filter=fail")

# Test discovery: --list-tests and --exact (see cest_discover_tests).
cest_add_cli_test(list_tests          0 "^pass[.]first\r?\npass[.]second\r?\npass[.]skipped\r?\n$" "--list-tests;--filter=pass")
cest_add_cli_test(list_tests_focus    0 "^focus[.]focused\r?\n$"           --list-tests)
cest_add_cli_test(list_tests_json     0 "\"path\": \"pass[.]skipped\", \"file\": \"[^\"]*test_runner_cli[.]cpp\", \"skipped\": true, \"focused\": false" "--list-tests=json;--filter=pass.skipped")
cest_add_cli_test(list_tests_json_focus 0 "\"path\": \"focus[.]focused\",.*\"focused\": true" --list-tests=json)
cest_add_cli_test(list_tests_no_match 2 "^$"                               "--list-tests;--filter=does-not-exist")
cest_add_cli_test(list_tests_bad      2 "'--list-tests' expects 'text' or 'json'" --list-tests=xml)
cest_add_cli_test(exact_special_chars 0 "Tests: +1 passed, 1 total"        "--exact=special.odd name (1) [x].y")
cest_add_cli_test(exact_not_substring 2 "Filtered: +[0-9]+ tests excluded" --exact=pass)
cest_add_cli_test(exact_with_filter   2 "'--exact' and '--filter' cannot be used together" "--exact=pass.first;--filter=pass")

# `it` and hooks written directly in a TEST_SUITE, outside any `describe`:
# the failing test is listed under its file, which is marked FAIL, and the
# root hooks do not leak into the other file.
add_executable(cest_root_level_fixture
    test_root_level.cpp
    test_root_level_other.cpp
)
target_link_libraries(cest_root_level_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(root_level_tests_reported cest_root_level_fixture 1
  "FAIL +[^ ]*test_root_level[.]cpp.*root fails [(].*Tests: +1 failed, 3 passed, 4 total")

# Including Cest leaks no <windows.h> macro (min / max, NOMINMAX, ...), and
# Cest still compiles after a <windows.h> included without NOMINMAX.
add_executable(cest_windows_header_tests
    test_windows_header.cpp
    test_windows_header_first.cpp
)
target_link_libraries(cest_windows_header_tests PRIVATE Cest::Cest)
add_test(NAME cest_windows_header_tests
         COMMAND cest_windows_header_tests --no-cache)

# A failed assertion is printed with `at <file>:<line>` under its message,
# in a test body and in a hook. `[^a]+` spans the line break and indent.
add_executable(cest_location_fixture test_location_fixture.cpp)
target_link_libraries(cest_location_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(location_in_test_body cest_location_fixture 1
  "toBe[(]2[)][^a]+at [^ ]*test_location_fixture[.]cpp:9")
cest_add_exit_code_test(location_in_hook cest_location_fixture 1
  "beforeEach threw: expect[(]1[)][.]toBe[(]3[)][^a]+at [^ ]*test_location_fixture[.]cpp:13")

# it.each: a failing row is reported by its own name, the other rows run,
# and two rows with the same name are warned about.
add_executable(cest_each_fixture test_each_fixture.cpp)
target_link_libraries(cest_each_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(each_failing_row cest_each_fixture 1
  "2 is odd.*Tests: +1 failed, 4 passed, 5 total" --no-random)
cest_add_exit_code_test(each_duplicate_name cest_each_fixture 1
  "warning: test \"same name[.]always the same\" is defined more than once" --no-random)

# ConsoleReporter(true): a tabulate table with tabulate, the Jest-style
# summary without it.
add_executable(cest_table_fixture test_table_fixture.cpp)
target_link_libraries(cest_table_fixture PRIVATE Cest::Cest)
if(CEST_WITH_TABULATE)
  cest_add_exit_code_test(console_summary_table cest_table_fixture 0
    "CEST_HAS_TABULATE=1.*Metric[^\n]*Value.*Tests[^\n]*1 passed, 1 total")
else()
  cest_add_exit_code_test(console_summary_table cest_table_fixture 0
    "CEST_HAS_TABULATE=0.*Tests: +1 passed, 1 total")
endif()

# Without Cest::Cest, nothing defines CEST_WITH_TABULATE or CEST_NO_TABULATE:
# the headers look for <tabulate/table.hpp> on the include path.
function(cest_add_table_detection_test name expected)
  add_executable(${name} test_table_fixture.cpp)
  target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_compile_features(${name} PRIVATE cxx_std_20)
  # What Cest::Cest would bring: the runner uses threads.
  target_link_libraries(${name} PRIVATE Threads::Threads)
  if(MSVC)
    target_compile_options(${name} PRIVATE /utf-8 /Zc:__cplusplus)
  endif()
  foreach(arg IN LISTS ARGN)
    if(arg STREQUAL "TABULATE")
      target_link_libraries(${name} PRIVATE tabulate::tabulate)
    else()
      target_compile_definitions(${name} PRIVATE ${arg})
    endif()
  endforeach()
  cest_add_exit_code_test(${name} ${name} 0 "CEST_HAS_TABULATE=${expected}")
endfunction()

cest_add_table_detection_test(table_detection_absent 0)
if(CEST_WITH_TABULATE)
  cest_add_table_detection_test(table_detection_found 1 TABULATE)
  cest_add_table_detection_test(table_detection_opt_out 0 TABULATE
    CEST_NO_TABULATE)
endif()

# The single header (single_include/, generated by tools/amalgamate.py)
# compiles on its own: this target does not link Cest::Cest, so include/ is
# not on its include path. The file is generated for releases only, so these
# tests are built only with CEST_SINGLE_HEADER_TESTS.
if(CEST_SINGLE_HEADER_TESTS)
  set(cest_single_header "${PROJECT_SOURCE_DIR}/single_include/cest/cest.hpp")
  if(NOT EXISTS "${cest_single_header}")
    message(FATAL_ERROR
      "CEST_SINGLE_HEADER_TESTS is ON but ${cest_single_header} does not "
      "exist: run python3 tools/amalgamate.py first")
  endif()
  add_executable(cest_single_header_tests
      single_header/main.cpp
      single_header/other.cpp
  )
  target_include_directories(cest_single_header_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/single_include")
  target_compile_features(cest_single_header_tests PRIVATE cxx_std_20)
  target_link_libraries(cest_single_header_tests PRIVATE Threads::Threads)
  target_compile_definitions(cest_single_header_tests PRIVATE
    CEST_TEST_PROJECT_VERSION="${PROJECT_VERSION}")
  if(CEST_WITH_TABULATE)
    target_link_libraries(cest_single_header_tests PRIVATE tabulate::tabulate)
    target_compile_definitions(cest_single_header_tests PRIVATE
      CEST_WITH_TABULATE)
  else()
    target_compile_definitions(cest_single_header_tests PRIVATE CEST_NO_TABULATE)
  endif()
  add_test(NAME cest_single_header_tests
           COMMAND cest_single_header_tests --no-cache)
endif()

# Crashes: without --isolate, the crashed test is named and the run exits
# with 4; with --isolate, the crash fails that test only. Sanitizers handle
# fatal signals themselves (and ThreadSanitizer reports the unsafe calls a
# crash report makes), so these scenarios are left out of sanitizer builds.
add_executable(cest_crash_fixture test_crash_fixture.cpp)
target_link_libraries(cest_crash_fixture PRIVATE Cest::Cest)
if(NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")
  cest_add_exit_code_test(crash_segfault cest_crash_fixture 4
    "test \"crash[.]dereferences null\" crashed: (SIGSEGV|access violation)" --filter=crash.dereferences)
  cest_add_exit_code_test(crash_abort cest_crash_fixture 4
    "test \"crash[.]aborts\" crashed: SIGABRT" --filter=crash.aborts)
  cest_add_exit_code_test(crash_in_hook cest_crash_fixture 4
    "beforeAll of \"hooks\" crashed: SIGABRT" --filter=hooks)
  cest_add_exit_code_test(crash_summary cest_crash_fixture 4
    "Tests: +1 failed, 1 passed, 2 total" --no-random "--filter=ok.passes|crash.aborts" -e)
  cest_add_exit_code_test(crash_isolate cest_crash_fixture 1
    "some output of the test.*crashed: (SIGSEGV|access violation).*crashed: SIGABRT.*Tests: +4 failed, 1 passed, 5 total"
    --isolate --no-random)
  cest_add_exit_code_test(crash_isolate_hook cest_crash_fixture 1
    "never runs.*crashed: SIGABRT [(]abort[)] in beforeAll" --isolate --no-random --filter=hooks)
  cest_add_exit_code_test(crash_parallel cest_crash_fixture 1
    "some output of the test.*crashed: (SIGSEGV|access violation).*crashed: SIGABRT.*beforeAll.*crashed: SIGABRT.*never runs.*Tests: +4 failed, 1 passed, 5 total"
    -j 3 --no-random)
  add_test(NAME crash_junit
           COMMAND ${CMAKE_COMMAND}
                   -DEXE=$<TARGET_FILE:cest_crash_fixture>
                   -DWORKDIR=${CMAKE_CURRENT_BINARY_DIR}/crash_scratch
                   -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckCrashJUnit.cmake)
endif()

# A test or hook that calls exit(0) must not end the run with success.
add_executable(cest_exit_fixture test_exit_fixture.cpp)
target_link_libraries(cest_exit_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(exit_in_test cest_exit_fixture 4
  "test \"exit[.]calls exit\" crashed: std::exit was called" --no-random --filter=exit.)
cest_add_exit_code_test(exit_summary cest_exit_fixture 4
  "Tests: +1 failed, 1 passed, 2 total" --no-random --filter=exit.)
cest_add_exit_code_test(exit_in_hook cest_exit_fixture 4
  "beforeAll of \"hook\" crashed: std::exit was called" --filter=hook)
cest_add_exit_code_test(exit_isolate cest_exit_fixture 1
  "crashed: std::exit was called.*Tests: +1 failed, 2 passed, 3 total" --isolate --no-random --filter=exit.)
cest_add_exit_code_test(exit_parallel cest_exit_fixture 1
  "crashed: std::exit was called.*Tests: +1 failed, 2 passed, 3 total" -j 2 --no-random --filter=exit.)
if(NOT APPLE)
  cest_add_exit_code_test(exit_quick cest_exit_fixture 4
    "test \"quick[.]calls quick_exit\" crashed: std::quick_exit was called" --filter=quick)
endif()

# Timeouts: the most specific timeout applies (it options, then
# cest::setTimeout, then --timeout); a test past it is reported by name and
# ends the run with 4, or with --isolate fails alone.
add_executable(cest_timeout_fixture test_timeout_fixture.cpp)
target_link_libraries(cest_timeout_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(timeout_own cest_timeout_fixture 4
  "test \"own[.]hangs\" timed out after 200 ms" --filter=own)
cest_add_exit_code_test(timeout_describe cest_timeout_fixture 4
  "test \"suite default[.]hangs\" timed out after 100 ms" "--filter=suite default")
cest_add_exit_code_test(timeout_command_line cest_timeout_fixture 4
  "test \"plain[.]sleeps\" timed out after 100 ms" --filter=plain --timeout=100)
cest_add_exit_code_test(timeout_no_limit cest_timeout_fixture 0
  "Tests: +1 passed" --filter=plain)
cest_add_exit_code_test(timeout_most_specific cest_timeout_fixture 0
  "Tests: +2 passed" "--filter=fast|specific" -e --timeout=10)
cest_add_exit_code_test(timeout_junit cest_timeout_fixture 4
  "timed out after 200 ms" --filter=own --reporter=junit:timeout_junit.xml)
cest_add_exit_code_test(timeout_isolate cest_timeout_fixture 1
  "timed out after 200 ms.*timed out after 100 ms.*timed out after 100 ms.*Tests: +3 failed, 2 passed, 5 total"
  --isolate --no-random --timeout=100)
cest_add_exit_code_test(timeout_parallel cest_timeout_fixture 1
  "timed out after 200 ms.*timed out after 100 ms.*timed out after 100 ms.*Tests: +3 failed, 2 passed, 5 total"
  -j 2 --no-random --timeout=100)

# Sharding: disjoint shards that together run every test, --shard and the
# environment variables, empty shards.
add_test(NAME sharding_scenarios
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:cest_tests>
                 -DTOTAL=4
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckShards.cmake)

# Soft expectations: every soft failure of a test is reported, with its
# location, then a hard failure; in process, with --isolate and with -j.
add_executable(cest_soft_fixture test_soft_fixture.cpp)
target_link_libraries(cest_soft_fixture PRIVATE Cest::Cest)
set(CEST_SOFT_EXPECTED
  "fails three times.*3 assertions failed.*1[)] expect[(]1[)].toBe[(]2[)].*2[)] expect[(]3[)].toBe[(]4[)].*3[)] expect[(]5[)].toBe[(]6[)].*fails once.*expect[(]7[)].toBe[(]8[)].*ends with a hard failure.*2 assertions failed.*1[)] expect[(]9[)].*2[)] expect[(]11[)].toBe[(]12[)].*Tests: +3 failed, 1 passed, 4 total")
cest_add_exit_code_test(soft_report cest_soft_fixture 1 "${CEST_SOFT_EXPECTED}" --no-random)
cest_add_exit_code_test(soft_isolate cest_soft_fixture 1 "${CEST_SOFT_EXPECTED}" --no-random --isolate)
cest_add_exit_code_test(soft_parallel cest_soft_fixture 1 "${CEST_SOFT_EXPECTED}" --no-random -j 2)
cest_add_exit_code_test(soft_not_reached cest_soft_fixture 1 "Tests: +1 failed, 1 total" --filter=hard)

# Context messages: shown under the failure of their scope, also for an
# exception, in process and with --isolate.
add_executable(cest_info_fixture test_info_fixture.cpp)
target_link_libraries(cest_info_fixture PRIVATE Cest::Cest)
set(CEST_INFO_EXPECTED
  "expect[(]false[)].toBe[(]true[)][^\n]*\n[^\n]*info: index 2[^\n]*\n[^\n]*info: values[[]i[]] := -3.*threw: file not found[^\n]*\n[^\n]*info: loading config.json.*Tests: +2 failed, 2 total")
cest_add_exit_code_test(info_report cest_info_fixture 1 "${CEST_INFO_EXPECTED}" --no-random)
cest_add_exit_code_test(info_isolate cest_info_fixture 1 "${CEST_INFO_EXPECTED}" --no-random --isolate)

# Run controls: --bail stops after n failures, --repeat runs everything n
# times, and retries (per test or --retries) run a failing test again and
# report it as flaky when a later run passes.
add_executable(cest_run_controls_fixture test_run_controls_fixture.cpp)
target_link_libraries(cest_run_controls_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(controls_bail cest_run_controls_fixture 1
  "Tests: +1 failed, 1 passed, 2 total.*stopped after 1 failed test[(]s[)] [(]--bail[)]" --no-random --filter=controls --bail)
cest_add_exit_code_test(controls_bail_isolate cest_run_controls_fixture 1
  "Tests: +1 failed, 1 passed, 2 total" --no-random --filter=controls --bail --isolate)
cest_add_exit_code_test(controls_bail_parallel cest_run_controls_fixture 1
  "Tests: +1 failed, 1 passed, 2 total" --no-random --filter=controls --bail -j 2)
cest_add_exit_code_test(controls_bail_two cest_run_controls_fixture 1
  "Tests: +2 failed, 1 passed, 3 total" --no-random --filter=controls --bail=2)
cest_add_exit_code_test(controls_repeat cest_run_controls_fixture 0
  "run 3 of 3.*3 run[(]s[)], all passed" "--filter=passes first" --repeat=3)
cest_add_exit_code_test(controls_repeat_failing cest_run_controls_fixture 1
  "2 run[(]s[)], 2 failed [(]run 1, 2[)]" "--filter=fails first" --repeat=2)
cest_add_exit_code_test(controls_repeat_bail cest_run_controls_fixture 1
  "1 run[(]s[)], 1 failed [(]run 1[)]" "--filter=fails first" --repeat=5 --bail)
cest_add_exit_code_test(controls_retry_option cest_run_controls_fixture 0
  "passes on its second run [(][^)]*[)] [(]flaky: passed on attempt 2[)]" "--filter=second run")
cest_add_exit_code_test(controls_retries_flag cest_run_controls_fixture 0
  "passes on its third run [(][^)]*[)] [(]flaky: passed on attempt 3[)]" "--filter=third run" --retries=2)
cest_add_exit_code_test(controls_retries_exhausted cest_run_controls_fixture 1
  "toBeGreaterThan[(]2[)].*failed 2 attempts" "--filter=third run" --retries=1)
cest_add_exit_code_test(controls_no_retries cest_run_controls_fixture 1
  "Tests: +1 failed, 1 total" "--filter=third run")
cest_add_exit_code_test(controls_retries_isolate cest_run_controls_fixture 0
  "flaky: passed on attempt 2.*flaky: passed on attempt 3" --filter=flaky --retries=2 --isolate --no-random)
cest_add_exit_code_test(controls_retries_parallel cest_run_controls_fixture 0
  "flaky: passed on attempt 2.*flaky: passed on attempt 3" --filter=flaky --retries=2 -j 2 --no-random)

# it.todo is reported and counted apart, and never fails the run; it.failing
# passes when its body fails, and fails with a hint when it passes.
add_executable(cest_todo_failing_fixture test_todo_failing_fixture.cpp)
target_link_libraries(cest_todo_failing_fixture PRIVATE Cest::Cest)
set(CEST_TODO_PASSING
  "todo handles leap years.*todo still a todo.*rounds half to even.*Tests: +2 todo, 3 passed, 5 total")
cest_add_exit_code_test(todo_report cest_todo_failing_fixture 0
  "${CEST_TODO_PASSING}" --no-random -e "--filter=^(planned|skipped describe|known bugs)[.]")
cest_add_exit_code_test(todo_summary_only cest_todo_failing_fixture 0
  "PASS 3 FAIL 0 SKIP 0 TODO 2 DURATION" --no-random -e "--filter=^(planned|skipped describe|known bugs)[.]" --summary-only)
cest_add_exit_code_test(todo_isolate cest_todo_failing_fixture 0
  "${CEST_TODO_PASSING}" --no-random -e "--filter=^(planned|skipped describe|known bugs)[.]" --isolate)
cest_add_exit_code_test(todo_parallel cest_todo_failing_fixture 0
  "${CEST_TODO_PASSING}" --no-random -e "--filter=^(planned|skipped describe|known bugs)[.]" -j 2)
cest_add_exit_code_test(todo_only_todos cest_todo_failing_fixture 0
  "Tests: +1 todo, 1 total" "--filter=leap years")
cest_add_exit_code_test(failing_passes cest_todo_failing_fixture 1
  "now passes.*this test was expected to fail, but it passed; remove `.failing`.*Tests: +1 failed, 1 total" "--filter=fixed bugs")
cest_add_exit_code_test(failing_passes_isolate cest_todo_failing_fixture 1
  "this test was expected to fail, but it passed" "--filter=fixed bugs" --isolate)
cest_add_exit_code_test(todo_list_json cest_todo_failing_fixture 0
  "leap years[^}]*\"todo\": true, \"failing\": false.*half to even[^}]*\"todo\": false, \"failing\": true" --list-tests=json)

# Colours: every other test runs with NO_COLOR. Here the console output of a
# run with a pass, a failure, a skip and a todo must contain escape codes.
string(ASCII 27 CEST_ESC)
add_test(NAME console_colors
         COMMAND ${CMAKE_COMMAND} -E env --unset=NO_COLOR
                 $<TARGET_FILE:cest_reporters_fixture> --no-cache --no-random
                 --filter=report)
set_tests_properties(console_colors PROPERTIES
  PASS_REGULAR_EXPRESSION "${CEST_ESC}\\[32m.*${CEST_ESC}\\[31m")

# The github, json and tap reporters, on stdout or in a file, alone or with
# the console reporter, in process, with --isolate and with -j.
add_executable(cest_reporters_fixture test_reporters_fixture.cpp)
target_link_libraries(cest_reporters_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(report_github cest_reporters_fixture 1
  "::error file=[^,]*test_reporters_fixture.cpp,line=11,title=report.fails::expect[(]1[)].toBe[(]2[)]" --filter=report --reporter=github)
cest_add_exit_code_test(report_github_isolate cest_reporters_fixture 1
  "::error file=[^,]*test_reporters_fixture.cpp,line=11,title=report.fails::.*::error file=[^,]*,title=crash.aborts::crashed: " --no-random --reporter=github --isolate)
cest_add_exit_code_test(report_tap cest_reporters_fixture 1
  "TAP version 14\n1..4\nok 1 - report.passes\nnot ok 2 - report.fails\n.*ok 3 - report.is skipped # SKIP\nnot ok 4 - report.is planned # TODO" --no-random --filter=report --reporter=tap)
cest_add_exit_code_test(report_tap_parallel cest_reporters_fixture 1
  "1..5\n.*not ok 5 - crash.aborts\n  ---\n  message: [|]-\n    crashed: " --no-random --reporter=tap -j 2)
cest_add_exit_code_test(report_json cest_reporters_fixture 1
  "\"seed\": null.*\"totals\": {\"passed\": 1, \"failed\": 1, \"skipped\": 1, \"todo\": 1, \"total\": 4}.*\"status\": \"failed\"[^}]*\"line\": 11}" --no-random --filter=report --reporter=json)
cest_add_exit_code_test(report_json_file cest_reporters_fixture 1
  "Tests: +1 failed" --filter=report --reporter=console
  "--reporter=json:${CMAKE_CURRENT_BINARY_DIR}/report_json_file/out.json")

# Tags (on tests, describes and the TEST_SUITE, inherited), --tag,
# --exclude-tag, --exclude, and the CTest labels made from tags.
add_executable(cest_tags_fixture test_tags_fixture.cpp)
target_link_libraries(cest_tags_fixture PRIVATE Cest::Cest)
cest_discover_tests(cest_tags_fixture TEST_PREFIX "tags: "
  PROPERTIES LABELS tagged)
cest_add_exit_code_test(tags_include cest_tags_fixture 0
  "reads big files.*downloads.*uploads.*Tests: +3 passed, 3 total.*Filtered: +2 tests excluded" --no-random --tag=slow)
cest_add_exit_code_test(tags_include_any cest_tags_fixture 0
  "Tests: +4 passed, 4 total" --tag=legacy --tag=network --tag=slow)
cest_add_exit_code_test(tags_exclude cest_tags_fixture 0
  "Tests: +2 passed, 2 total" --exclude-tag=slow)
cest_add_exit_code_test(tags_exclude_wins cest_tags_fixture 0
  "Tests: +1 passed, 1 total" --tag=slow --exclude-tag=network)
cest_add_exit_code_test(tags_inherited_root cest_tags_fixture 0
  "Tests: +5 passed, 5 total" --tag=fixture)
cest_add_exit_code_test(tags_none_match cest_tags_fixture 2
  "Filtered: +5 tests excluded" --tag=gpu)
cest_add_exit_code_test(tags_exclude_pattern cest_tags_fixture 0
  "reads numbers.*Tests: +1 passed, 1 total" --filter=parser --exclude=parser.legacy --exclude-tag=slow)
cest_add_exit_code_test(tags_exclude_regex cest_tags_fixture 0
  "Tests: +3 passed, 3 total" -e "--exclude=^network[.]")
cest_add_exit_code_test(tags_parallel cest_tags_fixture 0
  "Tests: +3 passed, 3 total" --tag=slow -j 2)
cest_add_exit_code_test(tags_list_json cest_tags_fixture 0
  "\"path\": \"network[.]uploads\"[^}]*\"tags\": [[]\"slow\", \"fixture\", \"network\"[]]" --list-tests=json)
cest_add_exit_code_test(tags_list_text cest_tags_fixture 0
  "network[.]uploads  [[]slow, fixture, network[]]\r?\n" --list-tests)
# Multi-config generators (Visual Studio) list a configuration's tests only
# with -C.
add_test(NAME tags_ctest_labels
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -N -L "^legacy$"
    "$<$<BOOL:$<CONFIG>>:-C;$<CONFIG>>"
  COMMAND_EXPAND_LISTS)
set_tests_properties(tags_ctest_labels PROPERTIES
  PASS_REGULAR_EXPRESSION "tags: parser[.]legacy[.]reads old files.*Total Tests: 1")
add_test(NAME tags_ctest_property_labels
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir ${CMAKE_BINARY_DIR} -N -L "^tagged$"
    "$<$<BOOL:$<CONFIG>>:-C;$<CONFIG>>"
  COMMAND_EXPAND_LISTS)
set_tests_properties(tags_ctest_property_labels PROPERTIES
  PASS_REGULAR_EXPRESSION "Total Tests: 5")

# Typed tests: one test (or describe) per type, named with the type, and
# ordinary tests otherwise (listing, filter, -j).
add_executable(cest_typed_fixture test_typed_fixture.cpp)
target_link_libraries(cest_typed_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(typed_list cest_typed_fixture 0
  "^math[.]adds zero <int>\r?\nmath[.]adds zero <long>\r?\nmath[.]adds zero <double>\r?\nmath[.]halves <int>\r?\nmath[.]halves <float>\r?\ncontainer <std::vector<int(, ?std::allocator<int> ?)?>>[.]starts empty\r?\ncontainer <std::deque<int(, ?std::allocator<int> ?)?>>[.]starts empty\r?\n$" --list-tests)
cest_add_exit_code_test(typed_failure_names_type cest_typed_fixture 1
  "> halves <float>\n *expect[(]1[.]5[)][.]toBe[(]1[)].*Tests: +1 failed, 6 passed, 7 total" --no-random)
cest_add_exit_code_test(typed_filter cest_typed_fixture 0
  "Tests: +1 passed, 1 total" "--filter=adds zero <long>")
cest_add_exit_code_test(typed_parallel cest_typed_fixture 1
  "halves <float>.*Tests: +1 failed, 6 passed, 7 total" --no-random -j 2)

# --slowest: the slowest tests after the summary, in order, in process,
# with -j and with --repeat (each test with its slowest run).
add_executable(cest_slowest_fixture test_slowest_fixture.cpp)
target_link_libraries(cest_slowest_fixture PRIVATE Cest::Cest)
set(CEST_SLOWEST_3
  "Ran all test suites[.]\n\nSlowest 3 tests:\n +[0-9.]+ s  timing[.]sleeps 300 ms +[^\n]*test_slowest_fixture[.]cpp\n +[0-9.]+ s  timing[.]sleeps 100 ms and fails +[^\n]*test_slowest_fixture[.]cpp\n +[0-9.]+ s  timing[.]is fast +[^\n]*test_slowest_fixture[.]cpp\n")
cest_add_exit_code_test(slowest_default cest_slowest_fixture 1
  "${CEST_SLOWEST_3}" --no-random --slowest)
cest_add_exit_code_test(slowest_count cest_slowest_fixture 1
  "Slowest 1 test:\n +[0-9.]+ s  timing[.]sleeps 300 ms +[^\n]*test_slowest_fixture[.]cpp\n$"
  --no-random --slowest=1)
cest_add_exit_code_test(slowest_parallel cest_slowest_fixture 1
  "${CEST_SLOWEST_3}" --slowest -j 2)
cest_add_exit_code_test(slowest_repeat cest_slowest_fixture 1
  "cest: run 2 of 2.*${CEST_SLOWEST_3}" --slowest --repeat=2)
# The slowest beforeAll / afterAll hooks, in a list of their own: in
# process, in the -j workers and the --isolate children, and with --repeat.
add_executable(cest_slowest_hooks_fixture test_slowest_hooks_fixture.cpp)
target_link_libraries(cest_slowest_hooks_fixture PRIVATE Cest::Cest)
set(CEST_SLOWEST_HOOKS
  "Slowest 3 beforeAll / afterAll hooks:\n +[0-9.]+ s  database [(]beforeAll[)] +[^\n]*test_slowest_hooks_fixture[.]cpp\n +[0-9.]+ s  cache [(]beforeAll[)] +[^\n]*test_slowest_hooks_fixture[.]cpp\n +[0-9.]+ s  database [(]afterAll[)] +[^\n]*test_slowest_hooks_fixture[.]cpp\n")
cest_add_exit_code_test(slowest_hooks cest_slowest_hooks_fixture 0
  "Slowest 3 tests:.*${CEST_SLOWEST_HOOKS}$" --no-random --slowest)
cest_add_exit_code_test(slowest_hooks_parallel cest_slowest_hooks_fixture 0
  "${CEST_SLOWEST_HOOKS}$" --slowest -j 2)
cest_add_exit_code_test(slowest_hooks_isolate cest_slowest_hooks_fixture 0
  "${CEST_SLOWEST_HOOKS}$" --slowest --isolate)
cest_add_exit_code_test(slowest_hooks_repeat cest_slowest_hooks_fixture 0
  "cest: run 2 of 2.*${CEST_SLOWEST_HOOKS}\ncest: 2 run[(]s[)], all passed" --slowest --repeat=2)
cest_add_exit_code_test(slowest_hooks_count cest_slowest_hooks_fixture 0
  "Slowest 1 beforeAll / afterAll hook:\n +[0-9.]+ s  database [(]beforeAll[)] +[^\n]*\n$"
  --no-random --slowest=1)
cest_add_exit_code_test(slowest_hooks_off cest_slowest_hooks_fixture 0
  "Ran all test suites[.]\n$" --no-random)

cest_add_exit_code_test(slowest_off cest_slowest_fixture 1
  "Ran all test suites[.]\n$" --no-random)
# Global setup and teardown: their order around the hooks and tests, a
# failing setup, teardown after a failure or a failing teardown, nothing
# for --list-tests or when no test is selected, --isolate and -j.
add_executable(cest_global_fixture test_global_fixture.cpp)
target_link_libraries(cest_global_fixture PRIVATE Cest::Cest)
add_executable(cest_global_fail_fixture test_global_fail_fixture.cpp)
target_link_libraries(cest_global_fail_fixture PRIVATE Cest::Cest)
cest_add_exit_code_test(global_order cest_global_fixture 0
  "@setup A\n@fixture setUp\n@setup B\n@beforeAll\n@test\n@afterAll\n@teardown C\n@fixture tearDown\n$"
  --no-random "--filter=see the fixture")
cest_add_exit_code_test(global_after_failure cest_global_fixture 1
  "@afterAll\n@teardown C\n@fixture tearDown\n$" --filter=fails)
cest_add_exit_code_test(global_teardown_throws cest_global_fixture 3
  "global teardown at [^\n]*test_global_fixture[.]cpp:[0-9]+ failed in its teardown: cannot stop the server\n@fixture tearDown\n$"
  "--filter=breaks the teardown")
cest_add_exit_code_test(global_setup_throws cest_global_fail_fixture 3
  "Tests: +0 total.*@fixture setUp\ncest: global setup at [^\n]*test_global_fail_fixture[.]cpp:[0-9]+ failed: no database\ncest: no test was run\n@fixture tearDown\n$")
cest_add_exit_code_test(global_list cest_global_fixture 0
  "^[^@]*$" --list-tests)
cest_add_exit_code_test(global_none_selected cest_global_fixture 2
  "^[^@]*$" --filter=does-not-exist)
cest_add_exit_code_test(global_isolate cest_global_fixture 0
  "Tests: +1 passed, 1 total" "--filter=see the fixture" --isolate)
cest_add_exit_code_test(global_parallel cest_global_fixture 1
  "Tests: +1 failed, 2 passed, 3 total" -j 2)

# Property-based tests: --property-cases and --seed reach cest::forAll,
# also in --isolate children and -j workers.
add_executable(cest_property_fixture test_property_fixture.cpp)
target_link_libraries(cest_property_fixture PRIVATE Cest::Cest)
set(CEST_PROPERTY_SEED
  "counterexample: [(]50[)]\n +seed: 1234 [(]rerun with --seed=1234[)]\n +expect[(]50[)][.]toBeLessThan[(]50[)]")
cest_add_exit_code_test(property_cases cest_property_fixture 0
  "Tests: +1 passed" --property-cases=7 "--filter=counts cases")
cest_add_exit_code_test(property_cases_isolate cest_property_fixture 0
  "Tests: +1 passed" --property-cases=7 "--filter=counts cases" --isolate)
cest_add_exit_code_test(property_cases_default cest_property_fixture 1
  "expect[(]100[)][.]toBe[(]7[)]" "--filter=counts cases")
cest_add_exit_code_test(property_cases_bad cest_property_fixture 2
  "'--property-cases' expects a positive number of cases" --property-cases=0)
cest_add_exit_code_test(property_seed cest_property_fixture 1
  "${CEST_PROPERTY_SEED}" --seed=1234 --filter=fails)
cest_add_exit_code_test(property_seed_isolate cest_property_fixture 1
  "${CEST_PROPERTY_SEED}" --seed=1234 --filter=fails --isolate)
cest_add_exit_code_test(property_seed_parallel cest_property_fixture 1
  "${CEST_PROPERTY_SEED}" --seed=1234 -j 2)

# Leak detection (CEST_LEAK_DETECTION): leaks found with --detect-leaks
# and per-test options, none on balanced code, also with --isolate and -j.
# AddressSanitizer, ThreadSanitizer and MemorySanitizer replace operator new
# themselves: there, the fixture only checks that detection says it is off.
add_executable(cest_leak_fixture test_leak_fixture.cpp)
target_link_libraries(cest_leak_fixture PRIVATE Cest::Cest)
if("${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize=[^ ]*(address|thread|memory)")
  cest_add_exit_code_test(leaks_under_sanitizer cest_leak_fixture 1
    "Tests: +1 failed, 7 passed, 8 total.*leak detection is off: built with a sanitizer"
    --no-random --detect-leaks)
else()
  set(CEST_LEAKS_FOUND
    "keeps one int[^\n]*\n *leaked 1 allocation, 4 bytes, during the test\n.*keeps an array, a nothrow and an aligned block[^\n]*\n *leaked 3 allocations, 80 bytes, during the test\n.*is checked without --detect-leaks[^\n]*\n *leaked 1 allocation, 4 bytes, during the test\n.*reports its failure, not a leak[^\n]*\n *expect[(]1[)][.]toBe[(]2[)].*Tests: +4 failed, 4 passed, 8 total")
  cest_add_exit_code_test(leaks_detect cest_leak_fixture 1
    "${CEST_LEAKS_FOUND}" --no-random --detect-leaks)
  cest_add_exit_code_test(leaks_detect_isolate cest_leak_fixture 1
    "${CEST_LEAKS_FOUND}" --no-random --detect-leaks --isolate)
  cest_add_exit_code_test(leaks_detect_parallel cest_leak_fixture 1
    "Tests: +4 failed, 4 passed, 8 total" --detect-leaks -j 2)
  cest_add_exit_code_test(leaks_off cest_leak_fixture 1
    "is checked without --detect-leaks[^\n]*\n *leaked 1 allocation, 4 bytes.*Tests: +2 failed, 6 passed, 8 total"
    --no-random)
endif()
# Without CEST_LEAK_DETECTION, --detect-leaks warns and checks nothing.
cest_add_exit_code_test(leaks_not_installed cest_runner_cli_fixture 0
  "leak detection is off: define CEST_LEAK_DETECTION in one source file"
  --detect-leaks --filter=pass)

# Benchmarks: skipped and listed without --benchmark, measured with it, in
# process, with --isolate and -j, and in the JSON report.
add_executable(cest_bench_fixture test_bench_fixture.cpp)
target_link_libraries(cest_bench_fixture PRIVATE Cest::Cest)
set(CEST_BENCH_LINE
  "Benchmarks:\n  bench sum 1000   mean [0-9.]+ [^ ]+   [^ ]+ [0-9.]+ [^ ]+   min [0-9.]+ [^ ]+   median [0-9.]+ [^ ]+   [(]5 samples [^ ]+ [0-9]+ iterations?[)]\n")
cest_add_exit_code_test(bench_skipped cest_bench_fixture 0
  "Benchmarks:\n  [^ ]+ sum 1000 [(]benchmarks[.]measures[)]\n  1 skipped; run with --benchmark to measure it\n")
cest_add_exit_code_test(bench_run cest_bench_fixture 0
  "${CEST_BENCH_LINE}" --benchmark-samples=5)
cest_add_exit_code_test(bench_isolate cest_bench_fixture 0
  "${CEST_BENCH_LINE}" --benchmark-samples=5 --isolate)
cest_add_exit_code_test(bench_parallel cest_bench_fixture 0
  "${CEST_BENCH_LINE}" --benchmark-samples=5 -j 2)
cest_add_exit_code_test(bench_json cest_bench_fixture 0
  "\"benchmarks\": [[]\n    {\"name\": \"sum 1000\", \"test\": \"benchmarks.measures\", \"skipped\": false, \"samples\": 5, \"iterations\": [0-9]+, \"meanNs\": [0-9.]+"
  --benchmark-samples=5 --reporter=json)
cest_add_exit_code_test(bench_json_skipped cest_bench_fixture 0
  "\"benchmarks\": [[]\n    {\"name\": \"sum 1000\", \"test\": \"benchmarks.measures\", \"skipped\": true}"
  --reporter=json)
cest_add_exit_code_test(bench_bad_samples cest_bench_fixture 2
  "'--benchmark-samples' expects a positive number of samples"
  --benchmark-samples=0)

# Asynchronous tests: a cest::Done test passes, fails from another thread
# or with done(error), and times out, in process, with --isolate and -j.
add_executable(cest_async_fixture test_async_fixture.cpp)
target_link_libraries(cest_async_fixture PRIVATE Cest::Cest)
set(CEST_ASYNC_DONE
  "fails on another thread\n *expect[(]4[)][.]toBe[(]5[)]\n *at [^\n]*test_async_fixture[.]cpp:21.*done[(]error[)]: connection refused.*done[(]error[)]: threw: bad reply.*Tests: +3 failed, 1 passed, 4 total")
cest_add_exit_code_test(async_done cest_async_fixture 1
  "${CEST_ASYNC_DONE}" --no-random --filter=done)
cest_add_exit_code_test(async_done_isolate cest_async_fixture 1
  "${CEST_ASYNC_DONE}" --no-random --filter=done --isolate)
cest_add_exit_code_test(async_done_parallel cest_async_fixture 1
  "${CEST_ASYNC_DONE}" --no-random --filter=done -j 2)
cest_add_exit_code_test(async_timeout cest_async_fixture 1
  "timed out after 300 ms.*Tests: +1 failed, 1 total" "--filter=times out" --isolate)
cest_add_exit_code_test(async_default_wait cest_async_fixture 1
  "done[(][)] was not called within 5000 ms; set a timeout to wait longer" "--filter=default time")

# Snapshots: written, matched, updated, obsolete, --ci and -j, in a scratch
# directory (see CheckSnapshots.cmake).
add_executable(cest_snapshot_fixture test_snapshot_fixture.cpp)
target_link_libraries(cest_snapshot_fixture PRIVATE Cest::Cest)
add_test(NAME snapshot_scenarios
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:cest_snapshot_fixture>
                 -DDIR=${CMAKE_CURRENT_BINARY_DIR}/snapshot_scenarios
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckSnapshots.cmake)

# -j: the same results, in the same order, as a run in one process.
add_test(NAME parallel_scenarios
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:cest_tests>
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckParallel.cmake)

# Ordering: --seed / --no-random and the failure cache. The scenarios live in
# CheckOrdering.cmake; each one runs in its own scratch directory.
add_test(NAME ordering_scenarios
         COMMAND ${CMAKE_COMMAND}
                 -DEXE=$<TARGET_FILE:cest_runner_order_fixture>
                 -DWORKDIR=${CMAKE_CURRENT_BINARY_DIR}/ordering_scratch
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckOrdering.cmake)
