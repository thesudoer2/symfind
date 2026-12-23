set(DEPENDENCIES
    ${LIBELF_STATIC_LIBRARY}
    ${ZLIB_STATIC_LIBRARY}
    ${zstd_LIBRARIES}
    re2::re2
    unordered_dense::unordered_dense
    robin_hood::robin_hood
    rapidfuzz::rapidfuzz
    tl::expected
    nlohmann_json::nlohmann_json
)

if (SYMFIND_SANITIZER STREQUAL "none")
    list(PREPEND DEPENDENCIES -static)
    list(APPEND DEPENDENCIES gperftools::gperftools ${LIBM_STATIC_LIBRARY})
else()
    list(APPEND DEPENDENCIES m)
endif()

add_library(symfind_objects OBJECT)

target_compile_definitions(symfind_objects PRIVATE SYMFIND_VERSION="${PROJECT_VERSION}")

target_include_directories(symfind_objects PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(symfind_objects PUBLIC
    ${DEPENDENCIES}
)

target_compile_options(symfind_objects PRIVATE
    ${SYMFIND_WARNING_FLAGS}
    ${SYMFIND_BUILD_FLAGS}
)

target_link_options(symfind_objects INTERFACE
    -Wl,--as-needed
    -Wl,--no-copy-dt-needed-entries
    ${SYMFIND_LINK_FLAGS}
)

add_subdirectory(config)
add_subdirectory(core)
add_subdirectory(database)
add_subdirectory(elf)
add_subdirectory(filesystem)
add_subdirectory(utils)

add_executable(${PROGRAM_NAME} Main.cpp)

target_compile_options(${PROGRAM_NAME} PRIVATE
    ${SYMFIND_WARNING_FLAGS}
    ${SYMFIND_BUILD_FLAGS}
)

target_link_libraries(${PROGRAM_NAME} PRIVATE symfind_objects)
