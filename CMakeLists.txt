cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

list(APPEND CMAKE_MODULE_PATH
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CommonModules"
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Modules"
)

include(CestHelpers)
include(CestInitDefaultVariables)

cest_init_cest_variables_pre()

# The version of Cest: version.hpp is generated from it (see CestVersion).
project(${Cest_ns}
  DESCRIPTION "A header-only C++20 test library inspired by Jest"
  LANGUAGES CXX
  VERSION 1.1.0
)

include(CestVersion)
cest_generate_version_header()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC OFF)

set(minReqMsvcVersion    19.29)
set(minRecGCCVersion     10.2)
set(minRecClangVersion   12)
set(minReqClangClVersion 14.0.3)

include(CestToolchainRequirement)
cest_toolchain_requirement(
  MSVC      ${minReqMsvcVersion}
  CLANG_CL  ${minReqClangClVersion}
  GCC       ${minRecGCCVersion}
  CLANG     ${minRecClangVersion}
)

include(FeatureSummary)
include(CestFeatureOptions)

cest_init_cmake_variables_pre()

feature_option(BUILD_TESTS
  "Build Cest unit tests" OFF
)

feature_option_dependent(MATCH_EQUAL_EXPORTED_BUILDTREE
  "Exported package configuration from the build tree is considered to match only \
  when the build type is equal" OFF
  "CMAKE_EXPORT_PACKAGE_REGISTRY AND NOT CEST_IS_MULTI_CONFIG" OFF
)

feature_option_dependent(MSVC_RUNTIME_DYNAMIC
  "Use MSVC dynamic runtime library (-MD) instead of static (-MT), also considers \
  a Debug configuration (-MTd, -MDd)" ON
  "MSVC AND NOT CEST_VCPKG AND NOT DEFINED VCPKG_CRT_LINKAGE AND \
  NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY"
  MSVC_RUNTIME_DYNAMIC-NOTFOUND
)

feature_option_environment(STRICT_MODE
  "Propagate strict compiler/linker options and Qt definitions using \
  the ${Cest_ns}::${CommonConfig_target} interface library to the user code \
  (highly recommended; can also be set with the CEST_STRICT_MODE environment variable)"
  CEST_STRICT_MODE OFF
)

feature_option(VERBOSE_CONFIGURE
  "Show information about PACKAGES_FOUND and PACKAGES_NOT_FOUND in the configure \
  output" OFF
)

mark_as_advanced(MATCH_EQUAL_EXPORTED_BUILDTREE)

# ---
include(CestMsvcParallel)
cest_msvc_parallel("\
  Enables /MP flag for parallel builds using MSVC. Specify an \
  integer value to control the number of threads used (Only \
  works on some older versions of Visual Studio). Setting to \
  ON lets the toolchain decide how many threads to use. Set to \
  OFF to disable /MP completely."
)

cest_init_cmake_variables()
cest_init_cest_variables()

cest_check_unsupported_build()

# ---

# tabulate is optional: it only draws the bordered summary of
# ConsoleReporter(/*useTable=*/true). Without it that summary falls back to the
# default Jest-style one.
find_package(tabulate CONFIG QUIET)
option(CEST_WITH_TABULATE
  "Use tabulate for the bordered console summary (ON when tabulate is found)"
  ${tabulate_FOUND})
if(CEST_WITH_TABULATE)
  cest_find_package(tabulate CONFIG REQUIRED)
endif()

# Timeouts, asynchronous tests and -j workers use threads. libc holds them on
# Windows, macOS and recent glibc, but not everywhere (FreeBSD needs
# -pthread).
set(THREADS_PREFER_PTHREAD_FLAG ON)
cest_find_package(Threads REQUIRED)

# ---

add_library(${Cest_target} INTERFACE)
add_library(${Cest_ns}::${Cest_target} ALIAS ${Cest_target})

add_library(${Mock_target} INTERFACE)
add_library(${Cest_ns}::${Mock_target} ALIAS ${Mock_target})

add_library(${MockStrict_target} INTERFACE)
add_library(${Cest_ns}::${MockStrict_target} ALIAS ${MockStrict_target})

# ---

target_link_libraries(${Cest_target} INTERFACE Threads::Threads)

# Always say which: the headers otherwise look for tabulate on the include
# path (see console_reporter.hpp).
if(CEST_WITH_TABULATE)
  target_link_libraries(${Cest_target} INTERFACE tabulate::tabulate)
  target_compile_definitions(${Cest_target} INTERFACE CEST_WITH_TABULATE)
else()
  target_compile_definitions(${Cest_target} INTERFACE CEST_NO_TABULATE)
endif()

target_link_libraries(${Mock_target} 
  INTERFACE 
    ${Cest_ns}::${Cest_target}
)

target_link_libraries(${MockStrict_target} 
  INTERFACE 
    ${Cest_ns}::${Cest_target}
)

# ---

feature_option(CEST_EXAMPLE
  "Build the Cest example application" OFF
)

feature_option(CEST_ENABLE_COVERAGE
  "Instrument the build for code coverage and add the 'coverage' target" OFF
)

# single_include/cest/cest.hpp is not committed: tools/amalgamate.py writes it
# for releases, and the release workflow turns this on to test it.
feature_option(CEST_SINGLE_HEADER_TESTS
  "Build the tests of the single header (run tools/amalgamate.py first)" OFF
)

feature_option(CEST_BUILD_DOCS
  "Add the 'docs' target: the Doxygen API reference (needs Doxygen)" OFF
)
if(CEST_BUILD_DOCS)
  include(CestDocs)
endif()

# ---

include(CestSources)
cest_sources(${Cest_target}_headers)

target_sources(${Cest_target} INTERFACE
  FILE_SET HEADERS
  BASE_DIRS ${PROJECT_SOURCE_DIR}/include ${CEST_VERSION_HEADER_DIR}
  FILES ${${Cest_target}_headers} ${CEST_VERSION_HEADER_DIR}/version.hpp
)

cest_sources_mock(${Mock_target}_headers)

target_sources(${Mock_target} INTERFACE
  FILE_SET HEADERS
  BASE_DIRS ${PROJECT_SOURCE_DIR}/include
  FILES ${${Mock_target}_headers}
)

target_sources(${MockStrict_target} INTERFACE
  FILE_SET HEADERS
  BASE_DIRS ${PROJECT_SOURCE_DIR}/include
  FILES ${${Mock_target}_headers}
)

# ---


# ---

target_include_directories(${Mock_target}
  INTERFACE "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
)
target_include_directories(${MockStrict_target}
  INTERFACE "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
)

# ---

set_target_properties(${Cest_target}
  PROPERTIES
    C_VISIBILITY_PRESET "hidden"
    CXX_VISIBILITY_PRESET "hidden"
    VISIBILITY_INLINES_HIDDEN YES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
    EXPORT_NAME ${Cest_ns}
)

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  set_property(
    TARGET ${Cest_target}
    PROPERTY OUTPUT_NAME "${Cest_target}${PROJECT_VERSION_MAJOR}"
  )
endif()

target_include_directories(${Cest_target}
  INTERFACE
    "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CEST_VERSION_HEADER_DIR}>"
)

# ---

target_compile_definitions(${Cest_target}
  INTERFACE
    PROJECT_CEST
    # Release build
    $<$<NOT:$<CONFIG:Debug>>:CEST_NO_DEBUG>
    # Debug build
    $<$<CONFIG:Debug>:CEST_DEBUG>
)

# ---

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  cest_set_rc_flags("-I \"${PROJECT_SOURCE_DIR}/resources\""
    "-I \"${CEST_VERSION_HEADER_DIR}\"")
endif()

include(CestResourceAndManifest)
cest_resource_and_manifest(${Cest_target}
  OUTPUT_DIR "${CEST_BUILD_GENDIR}/tmp/"
)

# ---

include(CestCommon)
cest_common(${CommonConfig_target}
  NAMESPACE ${Cest_ns}
  EXPORT NAME ${CommonConfig_target}
)

cest_mock_common(${Mock_target} ${MockStrict_target})

# What user code needs to compile against the headers, nothing more.
target_compile_features(${Cest_target} INTERFACE cxx_std_20)

# CommonConfig holds this project's own build settings (warnings as errors,
# UNICODE, NTDDI_VERSION, /guard:cf, ...). It reaches user code only when
# STRICT_MODE is on; Cest's own tests and examples link it directly.
if(STRICT_MODE)
  target_link_libraries(${Cest_target}
    INTERFACE ${Cest_ns}::${CommonConfig_target}
  )
endif()

# cest_discover_tests(): one CTest test per Cest test. Functions are global,
# so a project that adds Cest with add_subdirectory() or FetchContent can call
# it too; find_package(Cest) includes it from the package config.
include(CestDiscoverTests)

if(CEST_ENABLE_COVERAGE)
  include(CestCoverage)
  cest_enable_coverage_flags()
endif()

if(BUILD_TESTS)
  enable_testing()

  add_subdirectory(tests)
endif()

if(CEST_ENABLE_COVERAGE AND BUILD_TESTS)
  get_directory_property(cest_test_targets DIRECTORY tests BUILDSYSTEM_TARGETS)
  # single_include/ is a generated copy of include/, compiled by one test:
  # counted, it would measure the same code twice.
  cest_add_coverage_target(coverage DEPENDS ${cest_test_targets}
                           EXCLUDE "*/single_include/*")
endif()

if(CEST_EXAMPLE)
  add_subdirectory(examples)
endif()

# ---

include(CestDeployment)

cest_generate_find_dependency_calls(cest_find_dependency_calls)

cest_install_cest()

cest_export_build_tree()

if(BUILD_TREE_DEPLOY)
  cest_build_tree_deployment()
endif()

# ---
include(FeatureSummary)

#set_packages_properties()

if(VERBOSE_CONFIGURE)
  if(NOT CEST_IS_MULTI_CONFIG AND NOT CEST_BUILD_TYPE_LOWER STREQUAL "debug")
    message(STATUS "Disabled debug output and asserts")
  endif()

  feature_summary(WHAT ALL)
else()
  feature_summary(WHAT ENABLED_FEATURES DISABLED_FEATURES)
endif()