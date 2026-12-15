file(GLOB_RECURSE counters "${BUILD_DIR}/*.gcda")
if (counters)
    file(REMOVE ${counters})
endif()

set(report_dir "${BUILD_DIR}/coverage")
file(MAKE_DIRECTORY "${report_dir}")

execute_process(
    COMMAND "${CTEST}" --test-dir "${BUILD_DIR}" --output-on-failure --no-tests=error
    COMMAND_ERROR_IS_FATAL ANY
)
execute_process(
    COMMAND "${GCOVR}" "${BUILD_DIR}" --root "${SOURCE_DIR}" --gcov-executable "${GCOV}"
        --filter "^src/" --filter "^include/symfind/"
        --txt "${report_dir}/summary.txt" --print-summary
        --html-details "${report_dir}/index.html"
        --xml "${report_dir}/coverage.xml" --xml-pretty
        --json "${report_dir}/coverage.json"
    WORKING_DIRECTORY "${SOURCE_DIR}"
    COMMAND_ERROR_IS_FATAL ANY
)
