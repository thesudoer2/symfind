cmake_minimum_required(VERSION 3.22)
set(SYMFIND_VERSION "0.2.0" CACHE STRING "Version reported by the symfind executable")
project(symfind VERSION "${SYMFIND_VERSION}" LANGUAGES CXX)

set(PROGRAM_NAME ${PROJECT_NAME})

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

set(EXPORT_COMPILE_COMMANDS ON)

include(CompilerOptions)
include(BuildTypes)
include(Ccache)
include(Dependencies)

option(ENABLE_TESTS "Build the GoogleTest executables" OFF)
option(ENABLE_COVERAGE "Instrument a GCC Debug build and enable coverage reports" OFF)
option(ENABLE_BENCHMARKS "Build and run the performance workloads" OFF)
set(SYMFIND_SANITIZER "none" CACHE STRING "Sanitizer configuration: none, address, or thread")
set_property(CACHE SYMFIND_SANITIZER PROPERTY STRINGS none address thread)
if (NOT SYMFIND_SANITIZER STREQUAL "none")
    include(Sanitizers)
endif()
if (ENABLE_COVERAGE)
    include(Coverage)
endif()

add_subdirectory(src)

if (ENABLE_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()

if (ENABLE_BENCHMARKS)
    add_subdirectory(benchmark)
endif()
