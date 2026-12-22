# End-to-end checks of toMatchSnapshot, in a scratch directory: the first
# run writes the snapshots, the next ones match them, a change fails, -u
# rewrites it, a removed test leaves an obsolete snapshot that -u removes,
# --ci does not write, -j writes the same file, and a filter does not make
# the other tests' snapshots obsolete.
#
#   cmake -DEXE=<test_snapshot_fixture> -DDIR=<scratch dir> -P CheckSnapshots.cmake

if(NOT DEFINED EXE OR NOT DEFINED DIR)
  message(FATAL_ERROR "CheckSnapshots.cmake: EXE and DIR are required")
endif()

set(ENV{NO_COLOR} "1")
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
set(SNAP "${DIR}/snaps/test_snapshot_fixture.cpp.snap")

# run(<expected exit code> <regex the output must match> <args...>)
function(run expected pattern)
  execute_process(
    COMMAND "${EXE}" --no-cache --no-random --snapshot-dir=${DIR}/snaps ${ARGN}
    WORKING_DIRECTORY "${DIR}"
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    ENCODING UTF-8)
  set(all "${out}${err}")
  if(NOT code EQUAL expected)
    message(FATAL_ERROR "expected exit code ${expected}, got ${code}\n"
      "args: ${ARGN}\n${all}")
  endif()
  if(NOT all MATCHES "${pattern}")
    message(FATAL_ERROR "output does not match '${pattern}'\n"
      "args: ${ARGN}\n${all}")
  endif()
  set(RUN_OUT "${all}" PARENT_SCOPE)
endfunction()

function(expect_file_contains text)
  file(READ "${SNAP}" content)
  string(FIND "${content}" "${text}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${SNAP} does not contain '${text}':\n${content}")
  endif()
endfunction()

function(expect_file_lacks text)
  file(READ "${SNAP}" content)
  string(FIND "${content}" "${text}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${SNAP} still contains '${text}':\n${content}")
  endif()
endfunction()

# 1. First run: every snapshot is written, in a stable LF-only format.
set(ENV{CEST_FIXTURE_EXTRA} "1")
unset(ENV{CEST_FIXTURE_VALUE})
run(0 "Snapshots: +5 written, 5 total")
file(READ "${SNAP}" first)
string(FIND "${first}" "\r" cr)
if(NOT cr EQUAL -1)
  message(FATAL_ERROR "${SNAP} has CR line ends")
endif()
set(expected_first "# Cest snapshots, v1. Update them with --update-snapshots (-u).

test: extra.comes and goes
name: 1
| extra

test: invoice.keeps several lines
name: 1
| line 1
|
| line 3
|

test: invoice.names its snapshots
name: 1
| [1, 2]

test: invoice.names its snapshots
name: answer
| 42

test: invoice.renders
name: 1
| Total: v1
")
if(NOT first STREQUAL expected_first)
  message(FATAL_ERROR "unexpected snapshot file:\n${first}")
endif()

# 2. Second run: everything matches, nothing is rewritten.
run(0 "Snapshots: +5 passed, 5 total")
file(READ "${SNAP}" second)
if(NOT second STREQUAL first)
  message(FATAL_ERROR "a matching run changed ${SNAP}")
endif()

# 3. A changed value fails with both texts; the file keeps the old one.
set(ENV{CEST_FIXTURE_VALUE} "v2")
run(1 "does not match.*- snapshot: Total: v1.*[+] received: Total: v2.*Snapshots: +1 failed, 4 passed, 5 total")
expect_file_contains("| Total: v1")

# 4. -u rewrites it.
run(0 "Snapshots: +1 updated, 4 passed, 5 total" -u)
expect_file_contains("| Total: v2")
expect_file_lacks("| Total: v1")

# 5. A filter: the snapshots of the tests that do not run are not obsolete.
run(0 "Snapshots: +1 passed, 1 total" --filter=renders)
if(RUN_OUT MATCHES "obsolete")
  message(FATAL_ERROR "a filtered run reported obsolete snapshots:\n${RUN_OUT}")
endif()

# 6. A removed test leaves an obsolete snapshot, reported but kept...
unset(ENV{CEST_FIXTURE_EXTRA})
run(0 "obsolete snapshot.*extra[.]comes and goes [(]1[)].*Snapshots: +1 obsolete, 4 passed, 4 total")
expect_file_contains("test: extra.comes and goes")

# 7. ... until -u removes it.
run(0 "Snapshots: +1 removed, 4 passed, 4 total" -u)
expect_file_lacks("extra")

# 8. --ci does not write a missing snapshot.
file(REMOVE_RECURSE "${DIR}/snaps")
run(1 "with --ci, new snapshots are not written.*Snapshots: +3 failed, 3 total" --ci)
if(EXISTS "${SNAP}")
  message(FATAL_ERROR "--ci wrote ${SNAP}")
endif()

# 9. Worker processes report their snapshots to the parent, which writes
#    the same file as a run in one process.
set(ENV{CEST_FIXTURE_EXTRA} "1")
unset(ENV{CEST_FIXTURE_VALUE})
run(0 "Snapshots: +5 written, 5 total" -j 3)
file(READ "${SNAP}" parallel)
if(NOT parallel STREQUAL first)
  message(FATAL_ERROR "-j wrote a different file:\n${parallel}")
endif()
run(0 "Snapshots: +5 passed, 5 total" --isolate)
