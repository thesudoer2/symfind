if (ENABLE_COVERAGE)
    message(FATAL_ERROR "Configure coverage and sanitizers in separate build directories")
endif()

if (NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    message(FATAL_ERROR "SYMFIND_SANITIZER requires GCC or Clang")
endif()

if (SYMFIND_SANITIZER STREQUAL "address")
    set(sanitizer_flags -fsanitize=address,undefined -fno-sanitize-recover=all)
elseif (SYMFIND_SANITIZER STREQUAL "thread")
    set(sanitizer_flags -fsanitize=thread)
else()
    message(FATAL_ERROR "Unknown SYMFIND_SANITIZER: ${SYMFIND_SANITIZER}")
endif()

add_compile_options(${sanitizer_flags} -g -fno-omit-frame-pointer)
add_link_options(${sanitizer_flags})
