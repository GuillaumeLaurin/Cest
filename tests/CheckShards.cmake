# End-to-end checks of --shard and CEST_SHARD_INDEX / CEST_TOTAL_SHARDS:
# the shards are disjoint, together they list every test, the flag and the
# environment variables agree, an empty shard exits with 0, and a filter
# that matches nothing still exits with 2.
#
#   cmake -DEXE=<test binary> -DTOTAL=<number of shards> -P CheckShards.cmake

if(NOT DEFINED EXE OR NOT DEFINED TOTAL)
  message(FATAL_ERROR "CheckShards.cmake: EXE and TOTAL are required")
endif()

set(ENV{NO_COLOR} "1")
unset(ENV{CEST_SHARD_INDEX})
unset(ENV{CEST_TOTAL_SHARDS})

# run(<expected exit code> <args...>): sets RUN_OUT (stdout), RUN_ERR.
function(run expected)
  execute_process(
    COMMAND "${EXE}" --no-cache ${ARGN}
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    ENCODING UTF-8)
  if(NOT code EQUAL expected)
    message(FATAL_ERROR "expected exit code ${expected}, got ${code}\n"
      "args: ${ARGN}\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
  endif()
  set(RUN_OUT "${out}" PARENT_SCOPE)
  set(RUN_ERR "${err}" PARENT_SCOPE)
endfunction()

# The listed paths as a CMake list. `;` in a name would split it, so it is
# replaced first.
function(paths_of text out)
  string(REPLACE ";" "<semicolon>" text "${text}")
  string(REGEX REPLACE "\n$" "" text "${text}")
  if(text STREQUAL "")
    set(${out} "" PARENT_SCOPE)
  else()
    string(REPLACE "\n" ";" lines "${text}")
    set(${out} "${lines}" PARENT_SCOPE)
  endif()
endfunction()

run(0 --list-tests)
paths_of("${RUN_OUT}" all)
list(LENGTH all all_count)
if(all_count LESS TOTAL)
  message(FATAL_ERROR "need at least ${TOTAL} tests, got ${all_count}")
endif()

set(union "")
set(non_empty 0)
foreach(i RANGE 1 ${TOTAL})
  run(0 --list-tests --shard=${i}/${TOTAL})
  set(by_flag "${RUN_OUT}")
  paths_of("${by_flag}" shard)
  list(LENGTH shard shard_count)
  if(shard_count GREATER 0)
    math(EXPR non_empty "${non_empty} + 1")
  endif()
  list(APPEND union ${shard})

  set(ENV{CEST_SHARD_INDEX} "${i}")
  set(ENV{CEST_TOTAL_SHARDS} "${TOTAL}")
  run(0 --list-tests)
  unset(ENV{CEST_SHARD_INDEX})
  unset(ENV{CEST_TOTAL_SHARDS})
  if(NOT RUN_OUT STREQUAL by_flag)
    message(FATAL_ERROR "shard ${i}/${TOTAL}: the environment variables "
      "list other tests than --shard")
  endif()
endforeach()

# Disjoint and complete: every test appears exactly once in the union.
list(LENGTH union union_count)
if(NOT union_count EQUAL all_count)
  message(FATAL_ERROR
    "the shards list ${union_count} tests, the full run ${all_count}")
endif()
list(SORT all)
list(SORT union)
if(NOT all STREQUAL union)
  message(FATAL_ERROR "the shards do not list the same tests as the full run")
endif()
if(non_empty LESS 2)
  message(FATAL_ERROR "all tests landed in one shard")
endif()

# A shard runs: the summary counts the other shards' tests as filtered.
run(0 --shard=1/${TOTAL})
if(NOT RUN_OUT MATCHES "Filtered: +[0-9]+ tests excluded")
  message(FATAL_ERROR "a shard does not report the excluded tests:\n"
    "${RUN_OUT}")
endif()

# One test in two shards: one of them is empty, exits with 0 and says so.
list(GET all 0 first)
string(REPLACE "<semicolon>" ";" first "${first}")
set(empty_seen 0)
foreach(i 1 2)
  run(0 "--exact=${first}" --shard=${i}/2)
  if(RUN_ERR MATCHES "shard ${i}/2 has no tests")
    math(EXPR empty_seen "${empty_seen} + 1")
  elseif(NOT RUN_OUT MATCHES "1 passed")
    message(FATAL_ERROR "shard ${i}/2 of one test:\n${RUN_OUT}${RUN_ERR}")
  endif()
endforeach()
if(NOT empty_seen EQUAL 1)
  message(FATAL_ERROR "one of two shards of one test must be empty")
endif()

# A filter that matches nothing is still an error, sharded or not.
run(2 --filter=no-test-has-this-name --shard=1/${TOTAL})

# Invalid values exit with 2.
run(2 --shard=0/${TOTAL})
set(ENV{CEST_SHARD_INDEX} "1")
run(2)
unset(ENV{CEST_SHARD_INDEX})
