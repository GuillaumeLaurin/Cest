function(cest_sources out_headers)

  # Header files section
  set(headers)

  list(APPEND headers
    cest/macros/stringify.hpp
    cest/macros/compiler_detect.hpp
    cest/macros/matcher.hpp
    cest/macros/suite.hpp
    cest/macros/unique_name.hpp
    cest/bench.hpp
    cest/cli.hpp
    cest/property.hpp
    cest/reporters/i_reporter.hpp
    cest/reporters/console_reporter.hpp
    cest/reporters/junit_reporter.hpp
    cest/reporters/summary_reporter.hpp
    cest/reporters/record_reporter.hpp
    cest/reporters/github_reporter.hpp
    cest/reporters/json_reporter.hpp
    cest/reporters/tap_reporter.hpp
    cest/utils/test_path.hpp
    cest/utils/benchmark.hpp
    cest/utils/float_compare.hpp
    cest/utils/leak_detection.hpp
    cest/utils/type_name.hpp
    cest/utils/ordering.hpp
    cest/utils/failure_cache.hpp
    cest/utils/process.hpp
    cest/utils/snapshot.hpp
    cest/utils/coverage_flush.hpp
    cest/utils/crash_handler.hpp
    cest/utils/suite.hpp
    cest/utils/test_case.hpp
    cest/utils/colors.hpp
    cest/utils/diff.hpp
    cest/utils/source_location.hpp
    cest/utils/windows.hpp
    cest/core.hpp
    cest/core/arguments.hpp
    cest/core/async.hpp
    cest/core/child_protocol.hpp
    cest/core/death_test.hpp
    cest/core/dsl.hpp
    cest/core/expect.hpp
    cest/core/failure.hpp
    cest/core/global_hooks.hpp
    cest/core/info.hpp
    cest/core/leak_window.hpp
    cest/core/printers.hpp
    cest/core/runner.hpp
    cest/fixture.hpp
    cest/types.hpp
    cest/type_traits.hpp
    cest.hpp
  )

  list(SORT headers)
  list(SORT sources)

  list(TRANSFORM headers PREPEND "include/")

  set(${out_headers} ${headers} PARENT_SCOPE)

endfunction()

function(cest_sources_mock out_headers)

  # Header files section
  set(headers)

  list(APPEND headers
    cest/macros/attributes.hpp
    cest/mocks/call_order.hpp
    cest/mocks/arg_matchers.hpp
    cest/mocks/mock.hpp
    cest/mocks/spy.hpp
    cest/mocks/hot_patch.hpp
    cest/mocks/hot_patch_method.hpp
    cest/mocks/patch_list.hpp
    cest/mocks/vtable_guard.hpp
    mocks.hpp
  )

  list(SORT headers)
  list(SORT sources)

  list(TRANSFORM headers PREPEND "include/")

  set(${out_headers} ${headers} PARENT_SCOPE)

endfunction()