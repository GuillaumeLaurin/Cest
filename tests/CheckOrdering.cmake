# End-to-end checks of test ordering: --seed / --no-random and the failure
# cache (--failed-first, --failed-first-only, --cache-path, --no-cache).
#
#   cmake -DEXE=<test_runner_order binary> -DWORKDIR=<scratch dir>
#         -P CheckOrdering.cmake
#
# Every scenario runs in its own empty directory so the default
# `.cest-cache/` of one scenario never leaks into another.

if(NOT DEFINED EXE OR NOT DEFINED WORKDIR)
  message(FATAL_ERROR "CheckOrdering.cmake: EXE and WORKDIR are required")
endif()

set(ENV{NO_COLOR} "1")

# run(<scenario> <expected exit code> <env fail 0|1> <args...>)
# Runs EXE in WORKDIR/<scenario>. Sets RUN_OUT, and keeps the directory.
function(run scenario expected fail)
  set(dir "${WORKDIR}/${scenario}")
  file(MAKE_DIRECTORY "${dir}")
  if(fail)
    set(ENV{CEST_ORDER_FAIL} "1")
  else()
    unset(ENV{CEST_ORDER_FAIL})
  endif()
  execute_process(
    COMMAND "${EXE}" ${ARGN}
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  unset(ENV{CEST_ORDER_FAIL})
  if(NOT code EQUAL expected)
    message(FATAL_ERROR
      "[${scenario}] expected exit code ${expected}, got ${code}\n"
      "args: ${ARGN}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
  endif()
  set(RUN_OUT "${out}${err}" PARENT_SCOPE)
endfunction()

# test_order(<scenario> <junit file> <out var>): the test names, in run order.
function(test_order scenario junit outvar)
  file(READ "${WORKDIR}/${scenario}/${junit}" xml)
  string(REGEX MATCHALL "<testcase [^>]*name=\"[^\"]*\"" cases "${xml}")
  set(names "")
  foreach(c IN LISTS cases)
    string(REGEX REPLACE ".*name=\"([^\"]*)\"" "\\1" n "${c}")
    list(APPEND names "${n}")
  endforeach()
  set(${outvar} "${names}" PARENT_SCOPE)
endfunction()

function(expect_equal what actual expected)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "${what}:\n  expected: ${expected}\n  actual:   ${actual}")
  endif()
endfunction()

file(REMOVE_RECURSE "${WORKDIR}")
file(MAKE_DIRECTORY "${WORKDIR}")

set(registered "alpha.a1;alpha.a2;alpha.a3;beta.b1;beta.b2;gamma.g1")

# --- 1. First run: creates the cache and does not reorder -------------------
run(first_run 1 1 --no-random --failed-first --reporter=junit:order.xml)
test_order(first_run order.xml order)
expect_equal("first run keeps the registration order" "${order}" "${registered}")
file(READ "${WORKDIR}/first_run/.cest-cache/last-failures.txt" cached)
expect_equal("cache content after a failure" "${cached}" "beta.b1\n")

# --- 2. Second run: the failed test goes first, the cache is then cleared ---
file(COPY "${WORKDIR}/first_run/.cest-cache" DESTINATION "${WORKDIR}/second_run")
run(second_run 0 0 --no-random --failed-first --reporter=junit:order.xml)
test_order(second_run order.xml order)
expect_equal("failed-first order" "${order}"
  "beta.b1;beta.b2;alpha.a1;alpha.a2;alpha.a3;gamma.g1")
file(READ "${WORKDIR}/second_run/.cest-cache/last-failures.txt" cached)
expect_equal("an all-passing run clears the cache" "${cached}" "")

# --- 3. Without --failed-first the cache is written but never used ----------
file(COPY "${WORKDIR}/first_run/.cest-cache" DESTINATION "${WORKDIR}/no_reorder")
run(no_reorder 0 0 --no-random --reporter=junit:order.xml)
test_order(no_reorder order.xml order)
expect_equal("no reordering without the flag" "${order}" "${registered}")

# --- 4. --failed-first-only runs only the cached tests ----------------------
file(COPY "${WORKDIR}/first_run/.cest-cache" DESTINATION "${WORKDIR}/only")
run(only 0 0 --no-random --failed-first-only --reporter=console
    --reporter=junit:order.xml)
test_order(only order.xml order)
expect_equal("--failed-first-only" "${order}" "beta.b1")
if(NOT RUN_OUT MATCHES "5 tests excluded")
  message(FATAL_ERROR "--failed-first-only did not report what it excluded:\n${RUN_OUT}")
endif()

# --- 5. --failed-first-only with an empty cache runs everything -------------
run(only_empty 0 0 --no-random --failed-first-only --reporter=junit:order.xml)
test_order(only_empty order.xml order)
expect_equal("--failed-first-only with no cache" "${order}" "${registered}")

# --- 6. A filtered run does not forget failures it did not look at ----------
file(COPY "${WORKDIR}/first_run/.cest-cache" DESTINATION "${WORKDIR}/filtered")
run(filtered 0 0 --no-random --filter=alpha)
file(READ "${WORKDIR}/filtered/.cest-cache/last-failures.txt" cached)
expect_equal("cache after a filtered run" "${cached}" "beta.b1\n")

# --- 7. --cache-path and --no-cache -----------------------------------------
run(custom_path 1 1 --no-random --cache-path=somewhere/else)
if(NOT EXISTS "${WORKDIR}/custom_path/somewhere/else/last-failures.txt")
  message(FATAL_ERROR "--cache-path was not honoured")
endif()
if(EXISTS "${WORKDIR}/custom_path/.cest-cache")
  message(FATAL_ERROR "--cache-path should replace .cest-cache")
endif()

run(no_cache 1 1 --no-random --no-cache)
if(EXISTS "${WORKDIR}/no_cache/.cest-cache")
  message(FATAL_ERROR "--no-cache must not create a cache")
endif()

# --- 8. A corrupt cache is reported and ignored -----------------------------
file(MAKE_DIRECTORY "${WORKDIR}/corrupt/.cest-cache")
file(WRITE "${WORKDIR}/corrupt/.cest-cache/last-failures.txt" "beta.b1\n")
# A NUL byte cannot be written with file(WRITE); use a directory in place of
# the file instead: it exists but cannot be read as a file.
file(REMOVE "${WORKDIR}/corrupt/.cest-cache/last-failures.txt")
file(MAKE_DIRECTORY "${WORKDIR}/corrupt/.cest-cache/last-failures.txt")
run(corrupt 0 0 --no-random --failed-first --reporter=junit:order.xml)
if(NOT RUN_OUT MATCHES "warning")
  message(FATAL_ERROR "an unreadable cache should produce a warning:\n${RUN_OUT}")
endif()
test_order(corrupt order.xml order)
expect_equal("unreadable cache is ignored" "${order}" "${registered}")

# --- 9. Random order: the seed is printed and reproducible ------------------
run(seed_a 0 0 --seed=5 --no-cache --reporter=junit:a.xml --reporter=console)
if(NOT RUN_OUT MATCHES "Random seed: 5")
  message(FATAL_ERROR "the seed must be printed:\n${RUN_OUT}")
endif()
test_order(seed_a a.xml order_a)

run(seed_b 0 0 --seed=5 --no-cache --reporter=junit:a.xml)
test_order(seed_b a.xml order_b)
expect_equal("same seed, same order" "${order_a}" "${order_b}")

run(seed_c 0 0 --seed=6 --no-cache --reporter=junit:a.xml)
test_order(seed_c a.xml order_c)
if("${order_a}" STREQUAL "${order_c}")
  message(FATAL_ERROR "seeds 5 and 6 gave the same order: ${order_a}")
endif()

list(SORT order_a)
list(SORT order_c)
expect_equal("every test still runs once" "${order_a}" "${order_c}")

# Without a seed a fresh one is generated and printed.
run(random_default 0 0 --no-cache)
if(NOT RUN_OUT MATCHES "Random seed: [0-9]+")
  message(FATAL_ERROR "a randomized run must print its seed:\n${RUN_OUT}")
endif()

# --no-random prints no seed.
run(no_random 0 0 --no-cache --no-random)
if(RUN_OUT MATCHES "Random seed")
  message(FATAL_ERROR "--no-random must not print a seed:\n${RUN_OUT}")
endif()

# --failed-first keeps failed tests first even when the rest is shuffled.
file(COPY "${WORKDIR}/first_run/.cest-cache" DESTINATION "${WORKDIR}/shuffle_and_failed")
run(shuffle_and_failed 0 0 --seed=7 --failed-first --reporter=junit:order.xml)
test_order(shuffle_and_failed order.xml order)
list(GET order 0 first_test)
expect_equal("failed test stays first under --seed" "${first_test}" "beta.b1")

message(STATUS "ordering: all scenarios passed")
