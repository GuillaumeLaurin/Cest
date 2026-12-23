# CestCoverageCheck.cmake -- totals of an LCOV file, and the threshold check
# of cest_add_coverage_target(). Included by CestCoverageRun.cmake.
#
# cest_coverage_totals(<lcov file> <prefix>) sets, in the caller:
#
#   <prefix>_LINES / <prefix>_LINES_HIT         DA records
#   <prefix>_FUNCTIONS / <prefix>_FUNCTIONS_HIT functions of the source: the
#       instantiations of one template (or the copies of one inline function)
#       count once, hit when any of them ran. lcov and genhtml count every
#       instantiation instead, which makes header-only code look less covered
#       than it is.
#   <prefix>_BRANCHES / <prefix>_BRANCHES_HIT   BRDA records
#
# It reads the formats of lcov 1 (FN / FNDA), lcov 2 (FNL / FNA) and
# llvm-cov export (FN / FNDA).

include_guard(GLOBAL)

function(cest_coverage_totals lcov_file prefix)
  file(STRINGS "${lcov_file}" records
       REGEX "^(SF|DA|FN|FNDA|FNL|FNA|BRDA):")
  set(lines 0)
  set(lines_hit 0)
  set(branches 0)
  set(branches_hit 0)
  set(functions)
  set(functions_hit)
  set(file_index 0)
  foreach(record IN LISTS records)
    if(record MATCHES "^DA:[0-9]+,([0-9]+)")
      math(EXPR lines "${lines} + 1")
      if(CMAKE_MATCH_1 GREATER 0)
        math(EXPR lines_hit "${lines_hit} + 1")
      endif()
    elseif(record MATCHES "^BRDA:[^,]*,[^,]*,[^,]*,(.*)$")
      math(EXPR branches "${branches} + 1")
      if(NOT CMAKE_MATCH_1 STREQUAL "-" AND CMAKE_MATCH_1 GREATER 0)
        math(EXPR branches_hit "${branches_hit} + 1")
      endif()
    elseif(record MATCHES "^SF:")
      math(EXPR file_index "${file_index} + 1")
    elseif(record MATCHES "^FNL:([0-9]+),([0-9]+)")
      # lcov 2: one FNL per function, its FNA aliases name the index.
      set(key "${file_index}:${CMAKE_MATCH_2}")
      set(_fnl_${file_index}_${CMAKE_MATCH_1} "${key}")
      list(APPEND functions "${key}")
    elseif(record MATCHES "^FNA:([0-9]+),([0-9]+),")
      if(CMAKE_MATCH_2 GREATER 0)
        list(APPEND functions_hit "${_fnl_${file_index}_${CMAKE_MATCH_1}}")
      endif()
    elseif(record MATCHES "^FN:([0-9]+),(.*)$")
      # lcov 1 and llvm-cov: one FN per instantiation, keyed by its line.
      set(key "${file_index}:${CMAKE_MATCH_1}")
      string(MD5 name "${CMAKE_MATCH_2}")
      set(_fn_${file_index}_${name} "${key}")
      list(APPEND functions "${key}")
    elseif(record MATCHES "^FNDA:([0-9]+),(.*)$")
      if(CMAKE_MATCH_1 GREATER 0)
        string(MD5 name "${CMAKE_MATCH_2}")
        list(APPEND functions_hit "${_fn_${file_index}_${name}}")
      endif()
    endif()
  endforeach()
  list(REMOVE_DUPLICATES functions)
  list(REMOVE_DUPLICATES functions_hit)
  list(REMOVE_ITEM functions_hit "")
  list(LENGTH functions function_count)
  list(LENGTH functions_hit function_hit_count)
  set(${prefix}_LINES ${lines} PARENT_SCOPE)
  set(${prefix}_LINES_HIT ${lines_hit} PARENT_SCOPE)
  set(${prefix}_FUNCTIONS ${function_count} PARENT_SCOPE)
  set(${prefix}_FUNCTIONS_HIT ${function_hit_count} PARENT_SCOPE)
  set(${prefix}_BRANCHES ${branches} PARENT_SCOPE)
  set(${prefix}_BRANCHES_HIT ${branches_hit} PARENT_SCOPE)
endfunction()

# _cest_coverage_percent(<out> <hit> <total>): "92.3", one decimal, or "-"
# when there is nothing to count.
function(_cest_coverage_percent out hit total)
  if(total EQUAL 0)
    set(${out} "-" PARENT_SCOPE)
    return()
  endif()
  math(EXPR tenths "(${hit} * 1000 + ${total} / 2) / ${total}")
  math(EXPR whole "${tenths} / 10")
  math(EXPR decimal "${tenths} % 10")
  set(${out} "${whole}.${decimal}" PARENT_SCOPE)
endfunction()

# cest_coverage_check(<lcov file> <fail under> <fail under for branches>)
#
# Prints the totals; fails when the lines or functions are under the first
# percentage, or the branches under the second (empty: not checked).
# Percentages are whole numbers.
function(cest_coverage_check lcov_file fail_under fail_under_branches)
  cest_coverage_totals("${lcov_file}" cov)
  set(failures)
  foreach(kind LINES FUNCTIONS BRANCHES)
    string(TOLOWER "${kind}" name)
    _cest_coverage_percent(pct ${cov_${kind}_HIT} ${cov_${kind}})
    message(STATUS "Coverage: ${name} ${pct}% "
                   "(${cov_${kind}_HIT} of ${cov_${kind}})")
    if(kind STREQUAL "BRANCHES")
      set(threshold "${fail_under_branches}")
    else()
      set(threshold "${fail_under}")
    endif()
    if(NOT threshold STREQUAL "" AND cov_${kind} GREATER 0)
      math(EXPR scaled_hit "${cov_${kind}_HIT} * 100")
      math(EXPR scaled_needed "${threshold} * ${cov_${kind}}")
      if(scaled_hit LESS scaled_needed)
        list(APPEND failures "${name} ${pct}% < ${threshold}%")
      endif()
    endif()
  endforeach()
  if(failures)
    list(JOIN failures ", " text)
    message(FATAL_ERROR "Coverage is under the threshold: ${text}")
  endif()
endfunction()
