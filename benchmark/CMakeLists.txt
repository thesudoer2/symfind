find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_executable(symfind_dictionary_benchmark DictionarySize.cpp)
target_link_libraries(symfind_dictionary_benchmark PRIVATE symfind_objects)
target_compile_options(symfind_dictionary_benchmark PRIVATE ${SYMFIND_WARNING_FLAGS} ${SYMFIND_BUILD_FLAGS})

add_custom_target(benchmark_symfind
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/index_workload.py"
        --symfind "$<TARGET_FILE:symfind>" --compiler "${CMAKE_CXX_COMPILER}"
    COMMAND symfind_dictionary_benchmark
    DEPENDS symfind symfind_dictionary_benchmark
    USES_TERMINAL
    VERBATIM
)
