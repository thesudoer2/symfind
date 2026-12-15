if (NOT ENABLE_TESTS OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU" OR NOT CMAKE_BUILD_TYPE STREQUAL "DEBUG")
    message(FATAL_ERROR "ENABLE_COVERAGE requires GCC, a Debug build, and ENABLE_TESTS=ON")
endif()

find_program(GCOVR_EXECUTABLE gcovr REQUIRED)
execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" -print-prog-name=gcov
    OUTPUT_VARIABLE GCOV_EXECUTABLE
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)

# Tests also instantiate production templates from include/symfind.
add_compile_options(--coverage -fprofile-update=atomic)
add_link_options(--coverage)

add_custom_target(coverage
    COMMAND "${CMAKE_COMMAND}"
        "-DBUILD_DIR=${PROJECT_BINARY_DIR}"
        "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DCTEST=${CMAKE_CTEST_COMMAND}"
        "-DGCOVR=${GCOVR_EXECUTABLE}"
        "-DGCOV=${GCOV_EXECUTABLE}"
        -P "${CMAKE_CURRENT_LIST_DIR}/RunCoverage.cmake"
    DEPENDS symfind
    USES_TERMINAL
    VERBATIM
)
