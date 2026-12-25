# Builds the example against an installed nargs, as another project would.
cmake_minimum_required(VERSION 3.25)
project(nargs_find_package_test LANGUAGES CXX)

find_package(nargs 0.1 REQUIRED)
add_executable(consumer ../../examples/agent.cpp)
target_link_libraries(consumer PRIVATE nargs::nargs)
