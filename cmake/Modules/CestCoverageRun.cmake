# CestCoverageRun.cmake -- run by the target cest_add_coverage_target() makes:
#
#   cmake -DKIND=gcc|clang -DBINARY_DIR=... -DOUT_DIR=... -P CestCoverageRun.cmake
#
# Runs ctest, then turns the raw counters into OUT_DIR/coverage.lcov and
# OUT_DIR/html/. Inputs (all -D variables):
#
#   KIND            gcc | clang
#   BINARY_DIR      the build tree
#   OUT_DIR         where the report goes
#   CTEST_COMMAND   path to ctest
#   CONFIG          build configuration for multi-config generators (optional)
#   EXCLUDE         glob patterns to leave out, '|' separated
#   OBJECTS         test executables, '|' separated (clang only)
#   LCOV GENHTML GCOV              (gcc)
#   LLVM_COV LLVM_PROFDATA         (clang)
#   BRANCHES        ON: collect branch coverage (gcc; llvm-cov always does)
#   FAIL_UNDER FAIL_UNDER_BRANCHES  thresholds, see CestCoverageCheck.cmake

cmake_minimum_required(VERSION 3.25)

include("${CMAKE_CURRENT_LIST_DIR}/CestCoverageCheck.cmake")

string(REPLACE "|" ";" EXCLUDE "${EXCLUDE}")
string(REPLACE "|" ";" OBJECTS "${OBJECTS}")

file(REMOVE_RECURSE "${OUT_DIR}")
file(MAKE_DIRECTORY "${OUT_DIR}")

function(run_checked)
  execute_process(COMMAND ${ARGN} RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    string(REPLACE ";" " " printable "${ARGN}")
    message(FATAL_ERROR "Command failed (${rc}): ${printable}")
  endif()
endfunction()

# --- run the tests -----------------------------------------------------------

# A hung test fails after 5 minutes instead of holding the job.
set(ctest_args --output-on-failure --timeout 300)
if(CONFIG)
  list(APPEND ctest_args -C "${CONFIG}")
endif()

if(KIND STREQUAL "gcc")
  # Counters of an earlier run would be added to this one.
  file(GLOB_RECURSE stale "${BINARY_DIR}/*.gcda")
  if(stale)
    file(REMOVE ${stale})
  endif()
else()
  set(ENV{LLVM_PROFILE_FILE} "${OUT_DIR}/raw/%p-%m.profraw")
endif()

execute_process(
  COMMAND "${CTEST_COMMAND}" ${ctest_args}
  WORKING_DIRECTORY "${BINARY_DIR}"
  RESULT_VARIABLE tests_rc)

# The report is still produced when tests fail, but the target then fails too.

# --- collect -----------------------------------------------------------------

if(KIND STREQUAL "gcc")
  execute_process(COMMAND "${LCOV}" --version
                  OUTPUT_VARIABLE lcov_version_text ERROR_VARIABLE lcov_err)
  string(REGEX MATCH "[0-9]+\\.[0-9]+" lcov_version "${lcov_version_text}")
  set(capture_flags)
  set(remove_flags)
  set(html_flags)
  if(lcov_version VERSION_GREATER_EQUAL 2.0)
    # lcov 2 turns several harmless gcov quirks into errors.
    set(capture_flags --ignore-errors mismatch,negative,inconsistent)
    set(remove_flags --ignore-errors unused,inconsistent)
    set(html_flags --ignore-errors inconsistent,category)
  endif()
  if(BRANCHES)
    if(lcov_version VERSION_GREATER_EQUAL 2.0)
      set(branch_rc --rc branch_coverage=1)
      # Drop the branches gcc adds on lines without a condition.
      list(APPEND capture_flags --filter branch)
    else()
      set(branch_rc --rc lcov_branch_coverage=1)
    endif()
    list(APPEND capture_flags ${branch_rc})
    list(APPEND remove_flags ${branch_rc})
    list(APPEND html_flags --branch-coverage)
  endif()

  run_checked("${LCOV}" --capture --directory "${BINARY_DIR}"
              --gcov-tool "${GCOV}"
              --output-file "${OUT_DIR}/raw.info" ${capture_flags})
  run_checked("${LCOV}" --remove "${OUT_DIR}/raw.info" ${EXCLUDE}
              --output-file "${OUT_DIR}/coverage.lcov" ${remove_flags})
  file(REMOVE "${OUT_DIR}/raw.info")
  run_checked("${GENHTML}" "${OUT_DIR}/coverage.lcov"
              --output-directory "${OUT_DIR}/html" ${html_flags})
  execute_process(COMMAND "${LCOV}" --summary "${OUT_DIR}/coverage.lcov"
                  ${remove_flags})
else()
  file(GLOB profraws "${OUT_DIR}/raw/*.profraw")
  if(NOT profraws)
    message(FATAL_ERROR "No profile data was produced; did the tests run?")
  endif()
  # One profile per test process: passed in a file, since hundreds of paths
  # exceed the Windows command line.
  list(JOIN profraws "\n" profraw_list)
  file(WRITE "${OUT_DIR}/profraws.txt" "${profraw_list}\n")
  run_checked("${LLVM_PROFDATA}" merge -sparse -f "${OUT_DIR}/profraws.txt"
              -o "${OUT_DIR}/coverage.profdata")

  # llvm-cov takes the first binary positionally and the rest after -object.
  if(NOT OBJECTS)
    message(FATAL_ERROR "No test executables given to cest_add_coverage_target "
                        "(DEPENDS); llvm-cov needs them to map the counters.")
  endif()
  list(GET OBJECTS 0 first_object)
  set(object_args "${first_object}")
  list(REMOVE_AT OBJECTS 0)
  foreach(obj IN LISTS OBJECTS)
    list(APPEND object_args -object "${obj}")
  endforeach()

  # Globs -> the regular expressions llvm-cov wants.
  set(ignore_args)
  foreach(glob IN LISTS EXCLUDE)
    string(REPLACE "." "\\." re "${glob}")
    string(REPLACE "*" ".*" re "${re}")
    # llvm-cov sees the paths as the compiler wrote them: '\' on Windows.
    string(REPLACE "/" "[/\\]" re "${re}")
    list(APPEND ignore_args "-ignore-filename-regex=${re}")
  endforeach()

  execute_process(
    COMMAND "${LLVM_COV}" export -format=lcov
            "-instr-profile=${OUT_DIR}/coverage.profdata"
            ${object_args} ${ignore_args}
    OUTPUT_FILE "${OUT_DIR}/coverage.lcov" RESULT_VARIABLE export_rc)
  if(NOT export_rc EQUAL 0)
    message(FATAL_ERROR "llvm-cov export failed (${export_rc})")
  endif()
  run_checked("${LLVM_COV}" show -format=html "-output-dir=${OUT_DIR}/html"
              "-instr-profile=${OUT_DIR}/coverage.profdata"
              ${object_args} ${ignore_args})
  execute_process(
    COMMAND "${LLVM_COV}" report
            "-instr-profile=${OUT_DIR}/coverage.profdata"
            ${object_args} ${ignore_args})
endif()

message(STATUS "Coverage report: ${OUT_DIR}/coverage.lcov, ${OUT_DIR}/html/index.html")

# The totals cest prints, and its threshold. They count each function of
# the source once, unlike the lcov and llvm-cov summaries above.
cest_coverage_check("${OUT_DIR}/coverage.lcov" "${FAIL_UNDER}"
                    "${FAIL_UNDER_BRANCHES}")

if(NOT tests_rc EQUAL 0)
  message(FATAL_ERROR "Some tests failed (ctest exit code ${tests_rc})")
endif()
