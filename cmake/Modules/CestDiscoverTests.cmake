# CestDiscoverTests.cmake
#
#   cest_discover_tests(<target>
#     [EXTRA_ARGS <arg>...]
#     [WORKING_DIRECTORY <dir>]
#     [TEST_PREFIX <prefix>]
#     [TEST_SUFFIX <suffix>]
#     [PROPERTIES <name> <value>...]
#     [TEST_LIST <variable>]
#     [DISCOVERY_TIMEOUT <seconds>]
#     [DISCOVERY_MODE <POST_BUILD|PRE_TEST>]
#   )
#
# Registers one CTest test per Cest test (`it`) of <target>, like CMake's
# gtest_discover_tests(). The list comes from `<target> --list-tests=json`:
#
#   - POST_BUILD (default): after each build of <target>;
#   - PRE_TEST: when ctest starts, if <target> changed since the last listing
#     (use it when the binary cannot run on the build machine at build time).
#
# Each test runs `<target> --exact=<path> --no-random --no-cache <EXTRA_ARGS>`
# and is named `<TEST_PREFIX><path><TEST_SUFFIX>`. Skipped tests (`it.skip`)
# are registered as disabled. PROPERTIES are set on every test, and the names
# are stored in the CTest variable named by TEST_LIST (default
# `<target>_TESTS`).

include_guard(GLOBAL)

# `text` as a CMake bracket argument: [==[text]==], with enough `=` that
# nothing inside `text` closes it.
function(_cest_bracket out text)
  set(level "=")
  while(text MATCHES "]${level}]")
    string(APPEND level "=")
  endwhile()
  set(${out} "[${level}[${text}]${level}]" PARENT_SCOPE)
endfunction()

function(cest_discover_tests target)
  cmake_parse_arguments(PARSE_ARGV 1 arg ""
    "WORKING_DIRECTORY;TEST_PREFIX;TEST_SUFFIX;TEST_LIST;DISCOVERY_TIMEOUT;DISCOVERY_MODE"
    "EXTRA_ARGS;PROPERTIES")

  if(arg_UNPARSED_ARGUMENTS)
    message(FATAL_ERROR
      "cest_discover_tests: unexpected arguments: ${arg_UNPARSED_ARGUMENTS}")
  endif()
  if(NOT TARGET ${target})
    message(FATAL_ERROR "cest_discover_tests: '${target}' is not a target")
  endif()

  if(NOT arg_WORKING_DIRECTORY)
    set(arg_WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
  if(NOT arg_TEST_LIST)
    set(arg_TEST_LIST "${target}_TESTS")
  endif()
  if(NOT arg_DISCOVERY_TIMEOUT)
    set(arg_DISCOVERY_TIMEOUT 30)
  endif()
  if(NOT arg_DISCOVERY_MODE)
    set(arg_DISCOVERY_MODE POST_BUILD)
  endif()
  if(NOT arg_DISCOVERY_MODE MATCHES "^(POST_BUILD|PRE_TEST)$")
    message(FATAL_ERROR "cest_discover_tests: DISCOVERY_MODE must be "
                        "POST_BUILD or PRE_TEST, not '${arg_DISCOVERY_MODE}'")
  endif()

  set(dir "${CMAKE_CURRENT_BINARY_DIR}/cest_discover/${target}")
  set(script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CestDiscoverTestsImpl.cmake")

  # The parameters of one configuration, read by CestDiscoverTestsImpl.cmake.
  set(content "")
  foreach(var IN ITEMS WORKING_DIRECTORY TEST_PREFIX TEST_SUFFIX TEST_LIST
                       DISCOVERY_TIMEOUT)
    _cest_bracket(value "${arg_${var}}")
    string(APPEND content "set(CEST_${var} ${value})\n")
  endforeach()
  foreach(var IN ITEMS EXTRA_ARGS PROPERTIES)
    string(APPEND content "set(CEST_${var})\n")
    foreach(item IN LISTS arg_${var})
      _cest_bracket(value "${item}")
      string(APPEND content "list(APPEND CEST_${var} ${value})\n")
    endforeach()
  endforeach()
  string(APPEND content
    "set(CEST_TEST_EXECUTABLE [==[$<TARGET_FILE:${target}>]==])\n"
    "set(CEST_CTEST_FILE [==[${dir}/tests-$<CONFIG>.cmake]==])\n")
  file(GENERATE OUTPUT "${dir}/params-$<CONFIG>.cmake" CONTENT "${content}")

  if(arg_DISCOVERY_MODE STREQUAL "POST_BUILD")
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}"
              "-DCEST_PARAMS=${dir}/params-$<CONFIG>.cmake"
              -P "${script}"
      BYPRODUCTS "${dir}/tests-$<CONFIG>.cmake"
      COMMENT "Discovering the Cest tests of ${target}"
      VERBATIM)
  endif()

  # Read by ctest: include the tests of the configuration being tested.
  get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(multi_config)
    set(config "\${CTEST_CONFIGURATION_TYPE}")
  else()
    set(config "${CMAKE_BUILD_TYPE}")
  endif()
  set(include_file "${dir}/include.cmake")
  file(WRITE "${include_file}"
"set(_cest_params \"${dir}/params-${config}.cmake\")
if(NOT EXISTS \"\${_cest_params}\")
  add_test(${target}_NOT_BUILT ${target}_NOT_BUILT)
else()
  include(\"\${_cest_params}\")
  if(\"${arg_DISCOVERY_MODE}\" STREQUAL \"PRE_TEST\" AND
     (NOT EXISTS \"\${CEST_CTEST_FILE}\" OR
      \"\${CEST_TEST_EXECUTABLE}\" IS_NEWER_THAN \"\${CEST_CTEST_FILE}\"))
    include(\"${script}\")
  endif()
  if(EXISTS \"\${CEST_CTEST_FILE}\")
    include(\"\${CEST_CTEST_FILE}\")
  else()
    add_test(${target}_NOT_BUILT ${target}_NOT_BUILT)
  endif()
endif()
")
  set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${include_file}")
endfunction()
