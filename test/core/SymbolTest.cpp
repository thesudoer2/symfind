#include <gtest/gtest.h>

#include <symfind/core/Symbol.h>

namespace SymFind
{

TEST(SymbolTest, RendersMetadataIncludingUnknownAndUnsupportedValues)
{
    EXPECT_EQ(symbol_source_section_to_str(SymbolSourceSection::UNKNOWN), "UNKNOWN");
    EXPECT_EQ(symbol_source_section_to_str(SymbolSourceSection::SYMTAB), "SYMTABLE");
    EXPECT_EQ(symbol_source_section_to_str(SymbolSourceSection::DYNSYM), "DYNAMIC_SYMTABLE");
    EXPECT_EQ(symbol_source_section_to_str(static_cast<SymbolSourceSection>(255)), "INVALID");

    EXPECT_EQ(symbol_type_to_str(SymbolType::UNKNOWN), "UNKNOWN");
    EXPECT_EQ(symbol_type_to_str(SymbolType::NO_TYPE), "NO_TYPE");
    EXPECT_EQ(symbol_type_to_str(SymbolType::DATA_OBJ), "DATA");
    EXPECT_EQ(symbol_type_to_str(SymbolType::FUNC), "FUNCTION");
    EXPECT_EQ(symbol_type_to_str(SymbolType::RELOC_SYM), "RELOCATION_SYMBOL");
    EXPECT_EQ(symbol_type_to_str(SymbolType::FILE_SYM), "FILE_SYMBOL");
    EXPECT_EQ(symbol_type_to_str(static_cast<SymbolType>(255)), "INVALID");

    EXPECT_EQ(symbol_bind_to_str(SymbolBind::UNKNOWN), "UNKNOWN");
    EXPECT_EQ(symbol_bind_to_str(SymbolBind::LOCAL), "LOCAL");
    EXPECT_EQ(symbol_bind_to_str(SymbolBind::GLOBAL), "GLOBAL");
    EXPECT_EQ(symbol_bind_to_str(SymbolBind::WEAK), "WEAK");
    EXPECT_EQ(symbol_bind_to_str(static_cast<SymbolBind>(255)), "INVALID");

    EXPECT_EQ(symbol_visibility_to_str(SymbolVisibility::UNKNOWN), "UNKNOWN");
    EXPECT_EQ(symbol_visibility_to_str(SymbolVisibility::DEFAULT), "DEFAULT");
    EXPECT_EQ(symbol_visibility_to_str(SymbolVisibility::INTERNAL), "INTERNAL");
    EXPECT_EQ(symbol_visibility_to_str(SymbolVisibility::HIDDEN), "HIDDEN");
    EXPECT_EQ(symbol_visibility_to_str(SymbolVisibility::PROTECTED), "PROTECTED");
    EXPECT_EQ(symbol_visibility_to_str(static_cast<SymbolVisibility>(255)), "INVALID");
}

} // namespace SymFind
