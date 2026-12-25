cmake_minimum_required(VERSION 3.25)
project(nargs VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 16)
  message(FATAL_ERROR "nargs needs GCC 16 or later for C++26 reflection, found ${CMAKE_CXX_COMPILER_VERSION}. "
                      "Select another compiler with -DCMAKE_CXX_COMPILER=g++-16")
endif()

# Header-only: linking to nargs::nargs sets the include path and the compiler flags.
add_library(nargs INTERFACE)
add_library(nargs::nargs ALIAS nargs)
target_include_directories(nargs INTERFACE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                           $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
# -std is passed directly because older CMake versions do not know cxx_std_26 for GCC.
target_compile_options(nargs INTERFACE -std=c++26 -freflection)

# "cmake --install" puts the header and the files for find_package(nargs) in place.
option(NARGS_INSTALL "Install nargs" ${PROJECT_IS_TOP_LEVEL})
if(NARGS_INSTALL)
  include(CMakePackageConfigHelpers)
  set(NARGS_CMAKE_DIR ${CMAKE_INSTALL_DATADIR}/cmake/nargs)
  write_basic_package_version_file(nargsConfigVersion.cmake COMPATIBILITY SameMinorVersion ARCH_INDEPENDENT)
  install(TARGETS nargs EXPORT nargs)
  install(EXPORT nargs NAMESPACE nargs:: FILE nargsConfig.cmake DESTINATION ${NARGS_CMAKE_DIR})
  install(FILES include/nargs.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/nargsConfigVersion.cmake DESTINATION ${NARGS_CMAKE_DIR})
endif()

option(NARGS_BUILD_TESTS "Build the nargs tests and example" ${PROJECT_IS_TOP_LEVEL})
if(NARGS_BUILD_TESTS)
  enable_testing()

  # Uses an installed GoogleTest if there is one, and downloads it otherwise.
  include(FetchContent)
  FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
    URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
    FIND_PACKAGE_ARGS NAMES GTest)
  set(INSTALL_GTEST OFF)
  set(BUILD_GMOCK OFF)
  FetchContent_MakeAvailable(googletest)
  include(GoogleTest)

  add_executable(nargs_test tests/nargs_test.cpp)
  target_link_libraries(nargs_test PRIVATE nargs::nargs GTest::gtest_main)
  target_compile_options(nargs_test PRIVATE -Wall -Wextra)
  gtest_discover_tests(nargs_test)

  # The example is built and run as a test to keep it working.
  add_executable(agent examples/agent.cpp)
  target_link_libraries(agent PRIVATE nargs::nargs)
  target_compile_options(agent PRIVATE -Wall -Wextra)
  add_test(NAME agent COMMAND agent "fix the bug" --model demo)
endif()

# Developer targets: "format" rewrites the sources, "format-check" only fails if they need formatting.
if(PROJECT_IS_TOP_LEVEL)
  find_program(CLANG_FORMAT clang-format)
  if(CLANG_FORMAT)
    file(GLOB NARGS_SOURCES CONFIGURE_DEPENDS include/*.hpp tests/*.cpp examples/*.cpp)
    add_custom_target(format COMMAND ${CLANG_FORMAT} -i ${NARGS_SOURCES})
    add_custom_target(format-check COMMAND ${CLANG_FORMAT} --dry-run -Werror ${NARGS_SOURCES})
  endif()
endif()
