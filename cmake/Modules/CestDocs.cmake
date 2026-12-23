# CestDocs.cmake (build only, not installed)
#
# Adds the 'docs' target: the Doxygen API reference of include/.
#
#   cmake -B build -DCEST_BUILD_DOCS=ON
#   cmake --build build --target docs
#   # open build/docs/html/index.html
#
# Included from the top-level CMakeLists.txt when CEST_BUILD_DOCS is ON. A
# missing Doxygen is a warning, not an error. With Graphviz (dot), the pages
# also show class and include graphs.

include_guard(GLOBAL)

find_package(Doxygen OPTIONAL_COMPONENTS dot)

if(NOT DOXYGEN_FOUND)
  message(WARNING "CEST_BUILD_DOCS is ON but Doxygen was not found; the "
                  "'docs' target is unavailable.")
  return()
endif()

set(CEST_DOCS_OUTPUT_DIR "${PROJECT_BINARY_DIR}/docs")
if(TARGET Doxygen::dot)
  set(CEST_DOCS_HAVE_DOT YES)
else()
  set(CEST_DOCS_HAVE_DOT NO)
endif()

configure_file("${PROJECT_SOURCE_DIR}/docs/Doxyfile.in"
               "${PROJECT_BINARY_DIR}/Doxyfile" @ONLY)

add_custom_target(docs
  COMMAND Doxygen::doxygen "${PROJECT_BINARY_DIR}/Doxyfile"
  WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
  COMMENT "Generating the API reference in ${CEST_DOCS_OUTPUT_DIR}/html"
  VERBATIM)

message(STATUS "Cest: 'docs' target available (Doxygen ${DOXYGEN_VERSION}, "
               "dot: ${CEST_DOCS_HAVE_DOT})")
