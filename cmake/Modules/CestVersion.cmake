# The version given to project() is the single source of truth: version.hpp
# is generated from cmake/version.hpp.in.

include_guard(GLOBAL)

# Configure cmake/version.hpp.in into <build>/gen/include/version.hpp and set
# CEST_VERSION_HEADER_DIR to its directory, for the targets' include path and
# header file set.
function(cest_generate_version_header)
  if(PROJECT_VERSION_TWEAK STREQUAL "")
    set(CEST_VERSION_TWEAK 0)
  else()
    set(CEST_VERSION_TWEAK ${PROJECT_VERSION_TWEAK})
  endif()

  set(dir "${PROJECT_BINARY_DIR}/gen/include")
  configure_file("${PROJECT_SOURCE_DIR}/cmake/version.hpp.in"
    "${dir}/version.hpp" @ONLY NEWLINE_STYLE LF
  )

  set(CEST_VERSION_HEADER_DIR "${dir}" PARENT_SCOPE)
endfunction()
