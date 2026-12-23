# Using an installed Cest package: after `cmake --install`, or with the vcpkg
# port. CI builds this example against both, with
#   cmake -S examples/package -B build-pkg -DCMAKE_PREFIX_PATH=<prefix>
# or the vcpkg toolchain file.
cmake_minimum_required(VERSION 3.25)
project(cest_package_example CXX)

find_package(Cest CONFIG REQUIRED)

enable_testing()

# The core target: matchers, MockFn, the runner.
add_executable(package_tests package_tests.cpp)
target_link_libraries(package_tests PRIVATE Cest::Cest)
cest_discover_tests(package_tests)

# The hot-patching target sets compiler options of its own: check that they
# suit this project's compiler.
add_executable(package_mock_tests package_tests.cpp)
target_link_libraries(package_mock_tests PRIVATE Cest::Mock)
add_test(NAME package_mock_tests COMMAND package_mock_tests --no-cache)
