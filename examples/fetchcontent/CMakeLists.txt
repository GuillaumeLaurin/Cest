# Using Cest from another project with FetchContent: no install, no package
# manager. CI builds this example against the checked-out sources with
#   cmake -S examples/fetchcontent -B build-fc -DFETCHCONTENT_SOURCE_DIR_CEST=$PWD
cmake_minimum_required(VERSION 3.25)
project(cest_fetchcontent_example CXX)

include(FetchContent)
FetchContent_Declare(cest
  GIT_REPOSITORY https://github.com/GuillaumeLaurin/Cest.git
  GIT_TAG        main
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(cest)

add_executable(example_tests example_tests.cpp)
target_link_libraries(example_tests PRIVATE Cest::Cest)

enable_testing()
add_test(NAME example_tests COMMAND example_tests --no-cache)
