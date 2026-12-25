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

option(NARGS_BUILD_TESTS "Build the nargs tests and examples" ${PROJECT_IS_TOP_LEVEL})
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

  # Each case in compile_errors.cpp has to fail with its own message.
  function(nargs_compile_error case message)
    add_test(NAME CompileError.${case}
             COMMAND ${CMAKE_CXX_COMPILER} -std=c++26 -freflection -fsyntax-only -D${case}
                     -I${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_errors.cpp)
    set_tests_properties(CompileError.${case} PROPERTIES PASS_REGULAR_EXPRESSION "error: [^\n]*nargs: ${message}")
  endfunction()
  nargs_compile_error(BASE_CLASS "base classes are not supported")
  nargs_compile_error(NESTED_STRUCT "point: this type of member is not supported")
  nargs_compile_error(CHAR_MEMBER "letter: this type of member is not supported")
  nargs_compile_error(OPTIONAL_BOOL "color: this type of member is not supported")
  nargs_compile_error(VECTOR_OF_BOOL "colors: this type of member is not supported")
  nargs_compile_error(BAD_NAME "x: this name cannot be used")
  nargs_compile_error(BAD_SHORT_NAME "x: this letter cannot be a short name")
  nargs_compile_error(SAME_NAME "other: --max-turns is already used by max_turns")
  nargs_compile_error(SAME_NAME_AS_HELP "help: --help is already used by nargs")
  nargs_compile_error(SAME_NAME_AS_VERSION "version: --version is already used by nargs")
  nargs_compile_error(SAME_NAME_AS_NEGATED_FLAG "no_color: --no-color is already used by color")
  nargs_compile_error(SAME_SHORT_NAME "pid: -p is already used by port")
  nargs_compile_error(SAME_ENUMERATOR "mode: two enumerators have the same name, read-only")
  nargs_compile_error(VERSION_ON_MEMBER "x: the version belongs on the struct")
  nargs_compile_error(VALUE_NAME_ON_FLAG "x: only an option with a value can have a value name")
  nargs_compile_error(VALUE_NAME_ON_POSITIONAL "x: only an option with a value can have a value name")
  nargs_compile_error(POSITIONAL_BOOL "x: a bool cannot be positional")
  nargs_compile_error(POSITIONAL_WITH_SHORT_NAME "x: a positional argument cannot have a short name")
  nargs_compile_error(POSITIONAL_AFTER_VECTOR "x: all already takes all the rest")
  nargs_compile_error(REQUIRED_AFTER_OPTIONAL "y: a required argument cannot follow x, which is optional")
  nargs_compile_error(SAME_COMMAND "command: two commands have the same name, run")
  nargs_compile_error(BAD_COMMAND_NAME "command: the name of a command cannot be used")
  nargs_compile_error(COMMAND_NOT_A_STRUCT "command: every command has to be a plain struct")
  nargs_compile_error(VECTOR_OF_COMMANDS "commands: this type of member is not supported")
  nargs_compile_error(TWO_COMMAND_MEMBERS "other: command already holds the commands")
  nargs_compile_error(COMMAND_WITH_POSITIONAL "command: a struct with commands cannot have positional arguments")
  nargs_compile_error(ANNOTATION_ON_COMMANDS "command: annotations belong on the structs of the commands")
  nargs_compile_error(MISTAKE_IN_COMMAND "command: run: help: --help is already used by nargs")

  # The examples are built and run as tests to keep them working.
  add_executable(agent examples/agent.cpp)
  target_link_libraries(agent PRIVATE nargs::nargs)
  target_compile_options(agent PRIVATE -Wall -Wextra)
  add_test(NAME agent COMMAND agent "fix the bug" --model demo)

  add_executable(sessions examples/sessions.cpp)
  target_link_libraries(sessions PRIVATE nargs::nargs)
  target_compile_options(sessions PRIVATE -Wall -Wextra)
  add_test(NAME sessions COMMAND sessions --verbose run "fix the bug")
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
