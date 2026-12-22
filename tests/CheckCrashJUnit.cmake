# A crash still writes the JUnit report, with the crashed test as an
# <error type="Crash">, with and without --isolate.
#
#   cmake -DEXE=<cest_crash_fixture> -DWORKDIR=<scratch dir>
#         -P CheckCrashJUnit.cmake

if(NOT DEFINED EXE OR NOT DEFINED WORKDIR)
  message(FATAL_ERROR "CheckCrashJUnit.cmake: EXE and WORKDIR are required")
endif()

set(ENV{NO_COLOR} "1")
file(REMOVE_RECURSE "${WORKDIR}")
file(MAKE_DIRECTORY "${WORKDIR}")

function(check name expected)
  set(xml "${WORKDIR}/${name}.xml")
  execute_process(
    COMMAND "${EXE}" --no-cache --no-random "--reporter=junit:${xml}" ${ARGN}
    WORKING_DIRECTORY "${WORKDIR}"
    RESULT_VARIABLE code
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
  if(NOT code EQUAL expected)
    message(FATAL_ERROR "[${name}] expected exit code ${expected}, got "
      "${code}\n${out}${err}")
  endif()
  if(NOT EXISTS "${xml}")
    message(FATAL_ERROR "[${name}] no JUnit report was written\n${out}${err}")
  endif()
  file(READ "${xml}" report)
  if(NOT report MATCHES "name=\"crash[.]aborts\"[^>]*>[^<]*<error message=\"crashed: SIGABRT[^\"]*\" type=\"Crash\"")
    message(FATAL_ERROR "[${name}] the crash is not an <error>:\n${report}")
  endif()
  if(NOT report MATCHES "name=\"ok[.]passes\"")
    message(FATAL_ERROR "[${name}] the test before the crash is missing:\n"
      "${report}")
  endif()
endfunction()

check(in_process 4 "--filter=ok.passes|crash.aborts" -e)
check(isolated 1 "--filter=ok.passes|crash.aborts" -e --isolate)
