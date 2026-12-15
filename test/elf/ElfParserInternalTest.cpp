// White-box tests for the pure, header-undeclared helpers inside
// ElfParser.cpp: is_symbol_defined(), get_symbol_type(), get_symbol_bind(),
// get_symbol_visibility(), and the Demangler class.
//
// These aren't declared in ElfParser.h (only parse_symtables() is public),
// so the only way to reach them from a separate test file is to include the
// .cpp directly. To make that safe even if this test binary also links the
// real compiled libsymfind, the #include is wrapped in an anonymous
// namespace: everything ElfParser.cpp defines (including its `namespace
// SymFind { ... }` block) becomes nested inside this TU's anonymous
// namespace, giving it internal linkage here and avoiding any
// "multiple definition of SymFind::parse_symtables" link error. Unqualified
// and SymFind::-qualified lookups both still work from the rest of this file
// because of how anonymous namespaces splice into the enclosing scope.
//
// IMPORTANT: adjust the #include path below to wherever ElfParser.cpp
// actually lives relative to this test file in your tree.
//
// Build: needs the same dependencies ElfParser.cpp itself needs on the
// include path (libelf/gelf headers, symfind/utils/Expected.h,
// symfind/filesystem/FileWrapper.h, symfind/core/Symbol.h) plus
// GTest::gtest_main and -lelf at link time (even though we never call the
// libelf-touching functions here, they still need to resolve at link time).

#include <gtest/gtest.h>

namespace
{
#include "elf/ElfParser.cpp" // NOLINT -- deliberate whitebox inclusion, see comment above
} // namespace (anonymous)

#include <gelf.h>

#include <string>

namespace SymFind
{

// ---- is_symbol_defined ----------------------------------------------------

TEST(ElfParserInternalsTest, UndefinedSectionIndexMeansNotDefined)
{
    GElf_Sym sym{};
    sym.st_shndx = SHN_UNDEF;
    EXPECT_FALSE(SymFind::is_symbol_defined(sym));
}

TEST(ElfParserInternalsTest, NonUndefSectionIndexMeansDefined)
{
    GElf_Sym sym{};
    sym.st_shndx = 1; // any real section index
    EXPECT_TRUE(SymFind::is_symbol_defined(sym));
}

// ---- get_symbol_type -------------------------------------------------------

TEST(ElfParserInternalsTest, MapsKnownSymbolTypes)
{
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_NOTYPE)), SymFind::SymbolType::NO_TYPE);
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_FUNC)), SymFind::SymbolType::FUNC);
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_OBJECT)), SymFind::SymbolType::DATA_OBJ);
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_SECTION)), SymFind::SymbolType::RELOC_SYM);
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_FILE)), SymFind::SymbolType::FILE_SYM);
}

TEST(ElfParserInternalsTest, UnknownSymbolTypeMapsToUnknown)
{
    // STT_COMMON (5) isn't one of the explicitly-handled cases.
    EXPECT_EQ(SymFind::get_symbol_type(ELF64_ST_INFO(STB_GLOBAL, STT_COMMON)), SymFind::SymbolType::UNKNOWN);
}

// ---- get_symbol_bind --------------------------------------------------------

TEST(ElfParserInternalsTest, MapsKnownSymbolBindings)
{
    EXPECT_EQ(SymFind::get_symbol_bind(ELF64_ST_INFO(STB_LOCAL, STT_FUNC)), SymFind::SymbolBind::LOCAL);
    EXPECT_EQ(SymFind::get_symbol_bind(ELF64_ST_INFO(STB_WEAK, STT_FUNC)), SymFind::SymbolBind::WEAK);
    EXPECT_EQ(SymFind::get_symbol_bind(ELF64_ST_INFO(STB_GLOBAL, STT_FUNC)), SymFind::SymbolBind::GLOBAL);
}

TEST(ElfParserInternalsTest, UnknownSymbolBindMapsToUnknown)
{
    // 15 (STB_HIPROC-ish range) isn't one of LOCAL/WEAK/GLOBAL.
    EXPECT_EQ(SymFind::get_symbol_bind(ELF64_ST_INFO(15, STT_FUNC)), SymFind::SymbolBind::UNKNOWN);
}

// ---- get_symbol_visibility --------------------------------------------------

TEST(ElfParserInternalsTest, MapsKnownSymbolVisibilities)
{
    EXPECT_EQ(SymFind::get_symbol_visibility(STV_DEFAULT), SymFind::SymbolVisibility::DEFAULT);
    EXPECT_EQ(SymFind::get_symbol_visibility(STV_INTERNAL), SymFind::SymbolVisibility::INTERNAL);
    EXPECT_EQ(SymFind::get_symbol_visibility(STV_HIDDEN), SymFind::SymbolVisibility::HIDDEN);
    EXPECT_EQ(SymFind::get_symbol_visibility(STV_PROTECTED), SymFind::SymbolVisibility::PROTECTED);
}

TEST(ElfParserInternalsTest, UnknownVisibilityMapsToUnknown)
{
    EXPECT_EQ(SymFind::get_symbol_visibility(0x7), SymFind::SymbolVisibility::UNKNOWN);
}

// ---- Demangler ---------------------------------------------------------------

TEST(DemanglerTest, DemanglesValidItaniumMangledName)
{
    SymFind::Demangler demangler;
    // Itanium mangling of `int foo(int)`.
    EXPECT_EQ(demangler.demangle("_Z3fooi"), "foo(int)");
}

TEST(DemanglerTest, ReturnsOriginalStringForNonMangledInput)
{
    SymFind::Demangler demangler;
    // Not a valid mangled name -> __cxa_demangle fails -> original is returned unchanged.
    EXPECT_EQ(demangler.demangle("plain_c_symbol_name"), "plain_c_symbol_name");
}

TEST(DemanglerTest, HandlesMultipleCallsWithGrowingNames)
{
    SymFind::Demangler demangler;

    // Short name first, then a longer one, to exercise the internal buffer
    // potentially having to grow (abi::__cxa_demangle reallocs as needed).
    EXPECT_EQ(demangler.demangle("_Z1fi"), "f(int)");
    EXPECT_EQ(demangler.demangle("_Z3fooRKSt6vectorIiSaIiEE"), "foo(std::vector<int, std::allocator<int> > const&)");
}

TEST(DemanglerTest, EmptyStringIsReturnedUnchanged)
{
    SymFind::Demangler demangler;
    EXPECT_EQ(demangler.demangle(""), "");
}

} // namespace SymFind
