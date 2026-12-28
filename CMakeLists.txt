cmake_minimum_required(VERSION 3.25)

# Solution root: the bKRNL library and its tests.
project(bKRNLSolution LANGUAGES C CXX)

option(BKRNL_BUILD_SHARED "Also build bKRNL as a .so or .dll" ${PROJECT_IS_TOP_LEVEL})
option(BKRNL_BUILD_TEST_SUITE "Expose the native test suite to an embedding test driver" OFF)
option(BKRNL_BUILD_TESTS "Register bKRNL tests" ${PROJECT_IS_TOP_LEVEL})

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
endif()

if(BKRNL_BUILD_TESTS)
    enable_testing()
endif()

# Executables must be position independent so that they load above the title's addresses.
include(CheckPIESupported)
check_pie_supported()

add_subdirectory(bKRNL)

if(BKRNL_BUILD_TESTS OR BKRNL_BUILD_TEST_SUITE)
    add_subdirectory(tests)
endif()
if(BKRNL_BUILD_TESTS)
    include(cmake/FormatCheck.cmake)
    include(cmake/DocumentationCheck.cmake)
endif()
