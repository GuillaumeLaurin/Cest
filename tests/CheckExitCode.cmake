# Runs a test binary and checks its exit code and, optionally, its output.
#
#   cmake -DEXE=<binary> -DEXPECTED=<code> [-DOUTPUT_REGEX=<regex>]
#         [-DARGS=<arg1;arg2;...>] -P CheckExitCode.cmake
#
# ctest can only say "passed" or "failed", so this is how the exit codes
# documented in the README (0 / 1 / 2 / 3) are verified.

if(NOT DEFINED EXE OR NOT DEFINED EXPECTED)
  message(FATAL_ERROR "CheckExitCode.cmake: EXE and EXPECTED are required")
endif()

set(ENV{NO_COLOR} "1")

execute_process(
  COMMAND "${EXE}" ${ARGS}
  RESULT_VARIABLE actual
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
)

if(NOT actual EQUAL EXPECTED)
  message(FATAL_ERROR
    "Expected exit code ${EXPECTED}, got ${actual}\n"
    "args: ${ARGS}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
endif()

if(DEFINED OUTPUT_REGEX AND NOT "${out}${err}" MATCHES "${OUTPUT_REGEX}")
  message(FATAL_ERROR
    "Output does not match '${OUTPUT_REGEX}'\n"
    "args: ${ARGS}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
endif()
