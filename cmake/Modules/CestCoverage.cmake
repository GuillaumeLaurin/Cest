# CestCoverage.cmake
#
# Glue around the standard coverage collectors; cest does not ship a collector
# of its own.
#
#   cmake -DCEST_ENABLE_COVERAGE=ON ...
#
# adds the instrumentation flags for the compiler in use:
#
#   GCC            --coverage                                   (lcov + genhtml)
#   Clang          -fprofile-instr-generate -fcoverage-mapping  (llvm-cov)
#   MSVC           not supported natively; use clang-cl or an external tool such
#                  as OpenCppCoverage. A warning is printed and nothing is added.
#
# and cest_add_coverage_target() creates a target that runs the tests and
# writes <build>/coverage/coverage.lcov plus an HTML report in
# <build>/coverage/html/.
#
# Cache variables:
#
#   CEST_COVERAGE_EXCLUDE            Glob patterns left out of the report.
#   CEST_COVERAGE_FAIL_UNDER         A whole percentage: the coverage target
#                                    fails when the lines or the functions
#                                    are under it. Empty (default): no check.
#   CEST_COVERAGE_FAIL_UNDER_BRANCHES The same, for branches.
#   CEST_COVERAGE_BRANCHES           ON (default): collect branch coverage.
#   CEST_COVERAGE_INCLUDE_FRAMEWORK  OFF (default): the framework headers under
#                                    include/cest/ are excluded, so a project's
#                                    percentage is not inflated by framework
#                                    code. Turn it ON to measure cest itself.

include_guard(GLOBAL)

set(CEST_COVERAGE_EXCLUDE
  "/usr/*"
  "*/vcpkg_installed/*"
  "*/_deps/*"
  "*/examples/*"
  "*/tests/*"
  CACHE STRING "Glob patterns excluded from coverage reports")

set(CEST_COVERAGE_FAIL_UNDER "" CACHE STRING
  "Fail the coverage target under this percentage of lines or functions")
set(CEST_COVERAGE_FAIL_UNDER_BRANCHES "" CACHE STRING
  "Fail the coverage target under this percentage of branches")
option(CEST_COVERAGE_BRANCHES "Collect branch coverage" ON)

option(CEST_COVERAGE_INCLUDE_FRAMEWORK
  "Include the cest framework headers (include/cest/) in coverage reports" OFF)

set(_CEST_COVERAGE_RUN_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/CestCoverageRun.cmake")

# Which collector family the active compiler uses: gcc, clang or unsupported.
function(_cest_coverage_kind out)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(kind gcc)
  elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(kind clang)
  else()
    set(kind unsupported)
  endif()
  set(${out} ${kind} PARENT_SCOPE)
endfunction()

# Adds the instrumentation flags to every target defined afterwards.
function(cest_enable_coverage_flags)
  _cest_coverage_kind(kind)

  if(kind STREQUAL "gcc")
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
    # cest writes the counters before _Exit (utils/coverage_flush.hpp).
    add_compile_definitions(CEST_COVERAGE_GCOV)
  elseif(kind STREQUAL "clang")
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping -O0 -g)
    add_link_options(-fprofile-instr-generate)
    add_compile_definitions(CEST_COVERAGE_LLVM)
  else()
    message(WARNING
      "CEST_ENABLE_COVERAGE: ${CMAKE_CXX_COMPILER_ID} is not supported "
      "natively. Use Clang-CL (-fprofile-instr-generate -fcoverage-mapping) "
      "or an external tool such as OpenCppCoverage. No coverage flags added.")
  endif()
endfunction()

# cest_add_coverage_target(<name> [DEPENDS <targets>...] [EXCLUDE <globs>...])
#
# Creates the target <name> (conventionally "coverage") that
#   1. clears the counters of a previous run,
#   2. runs ctest,
#   3. writes <build>/coverage/coverage.lcov and <build>/coverage/html/.
#
# DEPENDS lists the test executables: the target rebuilds them first, and
# with Clang they are the binaries llvm-cov reads the mappings from. EXCLUDE
# adds patterns to CEST_COVERAGE_EXCLUDE.
function(cest_add_coverage_target name)
  cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "DEPENDS;EXCLUDE")

  _cest_coverage_kind(kind)
  if(kind STREQUAL "unsupported")
    message(WARNING "cest_add_coverage_target: no coverage target for "
                    "${CMAKE_CXX_COMPILER_ID}; see CestCoverage.cmake.")
    return()
  endif()

  if(kind STREQUAL "gcc")
    find_program(CEST_LCOV lcov)
    find_program(CEST_GENHTML genhtml)
    # gcov must come from the same GCC release as the compiler: prefer
    # "<compiler>-gcov" style names, then gcov-<major>, then plain gcov.
    get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(compiler_name "${CMAKE_CXX_COMPILER}" NAME)
    set(gcov_names)
    if(compiler_name MATCHES "g\\+\\+")
      string(REGEX REPLACE "g\\+\\+" "gcov" gcov_from_name "${compiler_name}")
      list(APPEND gcov_names ${gcov_from_name})
    endif()
    string(REGEX MATCH "^[0-9]+" gcc_major "${CMAKE_CXX_COMPILER_VERSION}")
    list(APPEND gcov_names gcov-${gcc_major} gcov)
    find_program(CEST_GCOV NAMES ${gcov_names} HINTS "${compiler_dir}")
    set(missing)
    foreach(tool CEST_LCOV CEST_GENHTML CEST_GCOV)
      if(NOT ${tool})
        list(APPEND missing ${tool})
      endif()
    endforeach()
  else()
    find_program(CEST_LLVM_COV NAMES llvm-cov llvm-cov-22 llvm-cov-21
                 llvm-cov-20 llvm-cov-19 llvm-cov-18)
    find_program(CEST_LLVM_PROFDATA NAMES llvm-profdata llvm-profdata-22
                 llvm-profdata-21 llvm-profdata-20 llvm-profdata-19
                 llvm-profdata-18)
    set(missing)
    foreach(tool CEST_LLVM_COV CEST_LLVM_PROFDATA)
      if(NOT ${tool})
        list(APPEND missing ${tool})
      endif()
    endforeach()
  endif()

  if(missing)
    message(WARNING "cest_add_coverage_target: not creating '${name}', "
                    "missing: ${missing} (install lcov, or llvm for Clang)")
    return()
  endif()

  set(exclude ${CEST_COVERAGE_EXCLUDE} ${ARG_EXCLUDE})
  if(NOT CEST_COVERAGE_INCLUDE_FRAMEWORK)
    list(APPEND exclude "*/include/cest/*" "*/include/cest.hpp"
                        "*/include/mocks.hpp")
  endif()
  list(REMOVE_DUPLICATES exclude)

  # Lists cross the command line joined with '|'.
  list(JOIN exclude "|" exclude_arg)
  set(objects)
  foreach(dep IN LISTS ARG_DEPENDS)
    list(APPEND objects "$<TARGET_FILE:${dep}>")
  endforeach()
  list(JOIN objects "|" objects_arg)

  set(config_arg)
  if(CMAKE_CONFIGURATION_TYPES)
    set(config_arg "-DCONFIG=$<CONFIG>")
  endif()

  add_custom_target(${name}
    COMMAND ${CMAKE_COMMAND}
      -DKIND=${kind}
      "-DBINARY_DIR=${CMAKE_BINARY_DIR}"
      "-DOUT_DIR=${CMAKE_BINARY_DIR}/coverage"
      "-DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
      "-DEXCLUDE=${exclude_arg}"
      "-DOBJECTS=${objects_arg}"
      "-DLCOV=${CEST_LCOV}"
      "-DGENHTML=${CEST_GENHTML}"
      "-DGCOV=${CEST_GCOV}"
      "-DLLVM_COV=${CEST_LLVM_COV}"
      "-DLLVM_PROFDATA=${CEST_LLVM_PROFDATA}"
      "-DFAIL_UNDER=${CEST_COVERAGE_FAIL_UNDER}"
      "-DFAIL_UNDER_BRANCHES=${CEST_COVERAGE_FAIL_UNDER_BRANCHES}"
      "-DBRANCHES=${CEST_COVERAGE_BRANCHES}"
      ${config_arg}
      -P "${_CEST_COVERAGE_RUN_SCRIPT}"
    DEPENDS ${ARG_DEPENDS}
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    COMMENT "Running the tests and collecting coverage"
    VERBATIM)
endfunction()
