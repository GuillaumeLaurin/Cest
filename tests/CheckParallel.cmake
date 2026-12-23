# End-to-end checks of -j: a run in worker processes reports the same
# tests, with the same results and in the same order, as a run in one
# process; -j 0 and --jobs=<n> are accepted.
#
#   cmake -DEXE=<test binary> -P CheckParallel.cmake

if(NOT DEFINED EXE)
  message(FATAL_ERROR "CheckParallel.cmake: EXE is required")
endif()

set(ENV{NO_COLOR} "1")

# run(<args...>): sets RUN_OUT to stdout, without durations, the Time: line
# and the measured benchmarks, which differ from run to run.
function(run)
  execute_process(
    COMMAND "${EXE}" --no-cache --no-random ${ARGN}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    ENCODING UTF-8)
  if(NOT code EQUAL 0)
    message(FATAL_ERROR "expected exit code 0, got ${code}\n"
      "args: ${ARGN}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
  endif()
  string(REGEX REPLACE "\\([^)\n]*\\)" "" out "${out}")
  string(REGEX REPLACE "\nTime:[^\n]*" "" out "${out}")
  string(REGEX REPLACE "\n  bench [^\n]*" "" out "${out}")
  set(RUN_OUT "${out}" PARENT_SCOPE)
endfunction()

run()
set(sequential "${RUN_OUT}")
if(NOT sequential MATCHES "Tests: +[^\n]*passed")
  message(FATAL_ERROR "no summary in the sequential run:\n${sequential}")
endif()

foreach(jobs "-j4" "--jobs=3" "-j0")
  if(jobs STREQUAL "-j4")
    run(-j 4)
  else()
    run(${jobs})
  endif()
  if(NOT RUN_OUT STREQUAL sequential)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/parallel_sequential.txt"
         "${sequential}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/parallel_${jobs}.txt"
         "${RUN_OUT}")
    message(FATAL_ERROR "the output with ${jobs} differs from the "
      "sequential run; see parallel_sequential.txt and parallel_${jobs}.txt")
  endif()
endforeach()
