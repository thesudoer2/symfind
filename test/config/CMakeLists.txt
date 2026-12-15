add_symfind_test_module(config
    CommandLineTest.cpp
    ConfigTest.cpp
    OptionParserTest.cpp
)

add_library(symfind_elf_fixture OBJECT SymbolFixture.cpp)
add_library(symfind_updated_elf_fixture OBJECT UpdatedSymbolFixture.cpp)
target_compile_definitions(symfind_test_objects_config PRIVATE
    SYMFIND_EXECUTABLE="$<TARGET_FILE:symfind>"
    SYMFIND_ELF_FIXTURE="$<TARGET_OBJECTS:symfind_elf_fixture>"
    SYMFIND_UPDATED_ELF_FIXTURE="$<TARGET_OBJECTS:symfind_updated_elf_fixture>"
)
add_dependencies(symfind_test_objects_config symfind symfind_elf_fixture symfind_updated_elf_fixture)
