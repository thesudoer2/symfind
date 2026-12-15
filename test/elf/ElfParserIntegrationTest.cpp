// Black-box tests for SymFind::parse_symtables() (declared in ElfParser.h).
//
// libelf's parsing logic is only meaningful against real ELF data, so these
// tests compile small C/C++ snippets to real object files / static archives
// at test time (via cc / c++ / ar) and run them through parse_symtables(),
// exactly as SymFinder.cpp's worker() does.
//
// Requires a working `cc`, `c++`, and `ar` on PATH and a Linux/ELF target;
// tests that need a specific tool GTEST_SKIP() if it isn't available, so this
// degrades gracefully on machines without a compiler.
//
// Build: link against your existing symfind include path + the compiled
// ElfParser translation unit (or the whole libsymfind), GTest::gtest_main.

#include <gtest/gtest.h>

#include <symfind/core/Symbol.h>
#include <symfind/elf/ElfParser.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "TestDirectory.h"
#include "TestProcess.h"

namespace fs = std::filesystem;

namespace SymFind
{

namespace
{

bool tool_available(const std::string &name)
{
    return SymFind::Test::run_process({name, "--version"}, "/dev/null") == 0;
}

bool compile_source(const std::string &compiler,
                    const std::string &source,
                    const fs::path &src_path,
                    const fs::path &out_path)
{
    {
        std::ofstream src_file(src_path);
        src_file << source;
    }
    return SymFind::Test::run_process({compiler, "-c", "-g0", "-O0", "-o", out_path.string(), src_path.string()},
                                      "/dev/null") == 0 &&
           fs::exists(out_path);
}

bool make_archive(const fs::path &archive_path, const std::vector<fs::path> &members)
{
    std::vector<std::string> command{"ar", "rcs", archive_path.string()};
    for (const auto &member : members)
    {
        command.push_back(member.string());
    }
    return SymFind::Test::run_process(std::move(command), "/dev/null") == 0 && fs::exists(archive_path);
}

std::optional<SymFind::SymbolEntry> find_symbol(const std::vector<SymFind::SymbolEntry> &symbols,
                                                const std::string &name)
{
    auto it =
        std::find_if(symbols.begin(), symbols.end(), [&](const SymFind::SymbolEntry &s) { return s.name == name; });
    if (it == symbols.end())
    {
        return std::nullopt;
    }
    return *it;
}

// Never-ignore callback, matching the shape used throughout the codebase:
// bool(const SymFind::SymbolEntry &).
bool never_ignore(const SymFind::SymbolEntry &) noexcept
{
    return false;
}

} // namespace

class ElfParserTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (!tool_available("cc"))
        {
            GTEST_SKIP() << "No 'cc' compiler available; skipping ElfParser integration tests.";
        }
    }

    std::vector<SymFind::SymbolEntry> parse_all(const std::string &file_path,
                                                const SymFind::SymbolShouldBeIgnoredCallback &ignore_cb = never_ignore,
                                                std::string *err_msg = nullptr)
    {
        std::vector<SymFind::SymbolEntry> collected;
        SymFind::TryStoreSymbolCallback store_cb = [&collected](SymFind::SymbolEntry &&entry) {
            collected.push_back(std::move(entry));
        };
        std::string local_err;
        bool ok = SymFind::parse_symtables(file_path, store_cb, ignore_cb, err_msg != nullptr ? err_msg : &local_err);
        last_parse_succeeded_ = ok;
        return collected;
    }

    SymFind::Test::Directory fixture_;
    bool last_parse_succeeded_ = false;
};

TEST_F(ElfParserTest, FindsDefinedGlobalFunctionSymbol)
{
    auto obj = fixture_.path / "defined.o";
    ASSERT_TRUE(
        compile_source("cc", "int my_test_function(int x) { return x + 1; }\n", fixture_.path / "defined.c", obj));

    auto symbols = parse_all(obj.string());
    ASSERT_TRUE(last_parse_succeeded_);

    auto sym = find_symbol(symbols, "my_test_function");
    ASSERT_TRUE(sym.has_value());
    EXPECT_TRUE(sym->metadata.is_defined);
    EXPECT_EQ(sym->metadata.type, SymFind::SymbolType::FUNC);
    EXPECT_EQ(sym->metadata.bind, SymFind::SymbolBind::GLOBAL);
}

TEST_F(ElfParserTest, DetectsUndefinedExternalSymbol)
{
    auto obj = fixture_.path / "undefined.o";
    ASSERT_TRUE(compile_source("cc",
                               "extern int external_undefined_symbol(void);\n"
                               "int caller(void) { return external_undefined_symbol(); }\n",
                               fixture_.path / "undefined.c",
                               obj));

    auto symbols = parse_all(obj.string());
    ASSERT_TRUE(last_parse_succeeded_);

    auto sym = find_symbol(symbols, "external_undefined_symbol");
    ASSERT_TRUE(sym.has_value());
    EXPECT_FALSE(sym->metadata.is_defined);
}

TEST_F(ElfParserTest, LocalStaticFunctionHasLocalBinding)
{
    auto obj = fixture_.path / "local.o";
    ASSERT_TRUE(compile_source("cc",
                               "static int local_helper(int x) { return x * 2; }\n"
                               "int uses_local_helper(int x) { return local_helper(x); }\n",
                               fixture_.path / "local.c",
                               obj));

    auto symbols = parse_all(obj.string());
    ASSERT_TRUE(last_parse_succeeded_);

    auto sym = find_symbol(symbols, "local_helper");
    ASSERT_TRUE(sym.has_value());
    EXPECT_EQ(sym->metadata.bind, SymFind::SymbolBind::LOCAL);
}

TEST_F(ElfParserTest, ReturnsFalseAndSetsErrMsgForMissingFile)
{
    std::string err_msg;
    auto symbols = parse_all((fixture_.path / "does_not_exist.o").string(), never_ignore, &err_msg);
    EXPECT_FALSE(last_parse_succeeded_);
    EXPECT_TRUE(symbols.empty());
    EXPECT_FALSE(err_msg.empty());
}

TEST_F(ElfParserTest, ReturnsFalseForNonElfFile)
{
    auto garbage = fixture_.path / "not_elf.txt";
    {
        std::ofstream f(garbage);
        f << "this is definitely not an ELF file\n";
    }

    std::string err_msg;
    auto symbols = parse_all(garbage.string(), never_ignore, &err_msg);
    EXPECT_FALSE(last_parse_succeeded_);
    EXPECT_TRUE(symbols.empty());
    EXPECT_FALSE(err_msg.empty());
}

TEST_F(ElfParserTest, IgnoreCallbackFiltersOutMatchingSymbols)
{
    auto obj = fixture_.path / "filter.o";
    ASSERT_TRUE(compile_source("cc",
                               "int keep_me_fn(void) { return 1; }\n"
                               "int skip_me_fn(void) { return 2; }\n",
                               fixture_.path / "filter.c",
                               obj));

    SymFind::SymbolShouldBeIgnoredCallback ignore_skip = [](const SymFind::SymbolEntry &entry) {
        return entry.name.find("skip_me") != std::string::npos;
    };

    auto symbols = parse_all(obj.string(), ignore_skip);
    ASSERT_TRUE(last_parse_succeeded_);

    EXPECT_TRUE(find_symbol(symbols, "keep_me_fn").has_value());
    EXPECT_FALSE(find_symbol(symbols, "skip_me_fn").has_value());
}

TEST_F(ElfParserTest, ParsesSymbolsFromEachMemberOfAStaticArchive)
{
    if (!tool_available("ar"))
    {
        GTEST_SKIP() << "No 'ar' available; skipping archive test.";
    }

    auto obj_a = fixture_.path / "member_a.o";
    auto obj_b = fixture_.path / "member_b.o";
    ASSERT_TRUE(compile_source("cc", "int archive_fn_one(void) { return 1; }\n", fixture_.path / "member_a.c", obj_a));
    ASSERT_TRUE(compile_source("cc", "int archive_fn_two(void) { return 2; }\n", fixture_.path / "member_b.c", obj_b));

    auto archive = fixture_.path / "libtest.a";
    ASSERT_TRUE(make_archive(archive, {obj_a, obj_b}));

    auto symbols = parse_all(archive.string());
    ASSERT_TRUE(last_parse_succeeded_);

    EXPECT_TRUE(find_symbol(symbols, "archive_fn_one").has_value());
    EXPECT_TRUE(find_symbol(symbols, "archive_fn_two").has_value());
}

TEST_F(ElfParserTest, DemanglesCxxSymbolNames)
{
    if (!tool_available("c++"))
    {
        GTEST_SKIP() << "No 'c++' compiler available; skipping demangling test.";
    }

    auto obj = fixture_.path / "mangled.o";
    ASSERT_TRUE(
        compile_source("c++", "int mangled_target_fn(int x) { return x + 1; }\n", fixture_.path / "mangled.cpp", obj));

    auto symbols = parse_all(obj.string());
    ASSERT_TRUE(last_parse_succeeded_);

    // The raw ELF symbol name is Itanium-mangled (e.g. "_Z17mangled_target_fni").
    // parse_symtable() demangles it before storing, so we should see the
    // demangled C++ signature, not the mangled form.
    bool found_demangled = std::any_of(symbols.begin(), symbols.end(), [](const SymFind::SymbolEntry &s) {
        return s.name.find("mangled_target_fn(int)") != std::string::npos;
    });
    bool found_raw_mangled = std::any_of(symbols.begin(), symbols.end(), [](const SymFind::SymbolEntry &s) {
        return s.name.rfind("_Z", 0) == 0 && s.name.find("mangled_target_fn") != std::string::npos;
    });

    EXPECT_TRUE(found_demangled);
    EXPECT_FALSE(found_raw_mangled);
}

TEST_F(ElfParserTest, ReportsFileOffsetsOnlyForFileBackedSymbols)
{
    auto obj = fixture_.path / "offset.o";
    ASSERT_TRUE(
        compile_source("cc", "unsigned char in_file = 0xa7; int zero_initialized;\n", fixture_.path / "offset.c", obj));
    const auto symbols = parse_all(obj.string());
    ASSERT_TRUE(last_parse_succeeded_);
    const auto initialized = find_symbol(symbols, "in_file");
    const auto zero = find_symbol(symbols, "zero_initialized");
    ASSERT_TRUE(initialized);
    ASSERT_TRUE(zero);
    EXPECT_TRUE(zero->metadata.is_defined);
    EXPECT_EQ(zero->metadata.offset, 0U);
    ASSERT_GT(initialized->metadata.offset, 0U);
    std::ifstream bytes(obj, std::ios::binary);
    bytes.seekg(initialized->metadata.offset);
    EXPECT_EQ(bytes.get(), 0xa7);
}

TEST_F(ElfParserTest, HandlesTruncatedObjects)
{
    auto obj = fixture_.path / "truncated.o";
    ASSERT_TRUE(compile_source("cc", "int external(void) { return 1; }\n", fixture_.path / "truncated.c", obj));
    fs::resize_file(obj, 24);
    std::string error;
    EXPECT_TRUE(parse_all(obj.string(), never_ignore, &error).empty());
    EXPECT_FALSE(last_parse_succeeded_);
    EXPECT_FALSE(error.empty());
}

} // namespace SymFind
