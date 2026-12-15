#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>

#include <nlohmann/json.hpp>

#include <symfind/database/Database.h>

#include "TestDirectory.h"

extern char **environ;

namespace SymFind
{

class CommandLineTest : public testing::Test
{
protected:
    void SetUp() override
    {
        std::filesystem::create_directory(scan_root);
        std::filesystem::copy_file(SYMFIND_ELF_FIXTURE, scan_root / "fixture.o");
        std::ofstream(config) << nlohmann::json{{"database_path", database},
                                                {"database_scan_path", scan_root},
                                                {"prune_bind_mounts", "false"}};
    }

    struct Result
    {
        int status = -1;
        std::string output;
    };

    Result run(std::initializer_list<std::string> arguments, bool use_config = true)
    {
        std::vector<std::string> owned{SYMFIND_EXECUTABLE};
        if (use_config)
        {
            owned.insert(owned.end(), {"--config", config.string()});
        }
        owned.insert(owned.end(), arguments);
        std::vector<char *> argv;
        for (auto &arg : owned)
        {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);

        auto capture = directory.path / "output";
        posix_spawn_file_actions_t actions;
        if (posix_spawn_file_actions_init(&actions) != 0)
        {
            return {};
        }
        pid_t child{};
        int spawn_error = posix_spawn_file_actions_addopen(&actions,
                                                           STDOUT_FILENO,
                                                           capture.c_str(),
                                                           O_WRONLY | O_CREAT | O_TRUNC,
                                                           0600);
        if (spawn_error == 0)
        {
            spawn_error = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
        }
        if (spawn_error == 0)
        {
            spawn_error = posix_spawn(&child, argv.front(), &actions, nullptr, argv.data(), environ);
        }
        posix_spawn_file_actions_destroy(&actions);
        if (spawn_error != 0)
        {
            ADD_FAILURE() << "posix_spawn failed with code " << spawn_error;
            return {};
        }

        int status{};
        while (waitpid(child, &status, 0) < 0)
        {
            if (errno != EINTR)
            {
                return {};
            }
        }
        std::ifstream output(capture);
        return {WIFEXITED(status) ? WEXITSTATUS(status) : -1,
                {std::istreambuf_iterator<char>(output), std::istreambuf_iterator<char>()}};
    }

    SymFind::Test::Directory directory;
    std::filesystem::path scan_root = directory.path / "scan";
    std::filesystem::path database = directory.path / "symbols.db";
    std::filesystem::path config = directory.path / "symfind.conf";
};

TEST_F(CommandLineTest, BuildsAndQueriesTheIndexWithTheScanTreeUnavailable)
{
    auto build = run({"-m", "build_db"});
    ASSERT_EQ(build.status, 0) << build.output;
    ASSERT_TRUE(std::filesystem::is_regular_file(database));
    std::filesystem::rename(scan_root, directory.path / "moved");

    auto exact = run({"symfind_exported"});
    ASSERT_EQ(exact.status, 0) << exact.output;
    EXPECT_NE(exact.output.find((scan_root / "fixture.o").string()), std::string::npos);
    EXPECT_EQ(exact.output.find("symfind_imported"), std::string::npos);

    auto regex = run({"-r", "^symfind_(exported|imported)$", "--symbol-visibility", "both"});
    ASSERT_EQ(regex.status, 0) << regex.output;
    EXPECT_NE(regex.output.find("symfind_exported"), std::string::npos);
    EXPECT_NE(regex.output.find("symfind_imported"), std::string::npos);

    auto fuzzy = run({"-f", "symfind_exproted"});
    ASSERT_EQ(fuzzy.status, 0) << fuzzy.output;
    EXPECT_NE(fuzzy.output.find("symfind_exported"), std::string::npos);

    auto missing = run({"missing_symbol"});
    EXPECT_EQ(missing.status, 1) << missing.output;
    EXPECT_NE(missing.output.find("Symbol not found"), std::string::npos);
}

TEST_F(CommandLineTest, FreeRunHonorsRuntimeAndDefinedFilters)
{
    auto runtime =
        run({"-m", "free_run", "-s", scan_root.string(), "--symbol-visibility", "runtime", "-r", "^symfind_"});
    ASSERT_EQ(runtime.status, 0) << runtime.output;
    EXPECT_NE(runtime.output.find("symfind_imported"), std::string::npos);
    EXPECT_EQ(runtime.output.find("symfind_exported"), std::string::npos);

    auto defined = run({"-m", "free_run", "symfind_imported"});
    ASSERT_EQ(defined.status, 0) << defined.output;
    EXPECT_EQ(defined.output.find("symfind_imported"), std::string::npos);
}

TEST_F(CommandLineTest, CanSearchRawOrDemangledNames)
{
    const auto demangled = run({"-m", "free_run", "symfind_cpp_fixture(int)"});
    ASSERT_EQ(demangled.status, 0) << demangled.output;
    EXPECT_NE(demangled.output.find("symfind_cpp_fixture(int)"), std::string::npos);
    const auto raw = run({"-m", "free_run", "--no-demangle", "_Z19symfind_cpp_fixturei"});
    ASSERT_EQ(raw.status, 0) << raw.output;
    EXPECT_NE(raw.output.find("_Z19symfind_cpp_fixturei"), std::string::npos);
    EXPECT_EQ(run({"--no-demangle", "symfind_cpp_fixture"}).status, 1);
}

TEST_F(CommandLineTest, ReportsInvalidRegexMissingConfigurationAndMissingDatabase)
{
    auto invalid_regex = run({"-r", "["});
    EXPECT_EQ(invalid_regex.status, 1);
    EXPECT_NE(invalid_regex.output.find("Invalid regular expression"), std::string::npos);
    auto missing_db = run({"symfind_exported"});
    EXPECT_EQ(missing_db.status, 1);
    EXPECT_NE(missing_db.output.find(database.string()), std::string::npos);
    std::filesystem::remove(config);
    auto missing_config = run({"symfind_exported"});
    EXPECT_EQ(missing_config.status, 1);
    EXPECT_NE(missing_config.output.find("Parsing configuration failed"), std::string::npos);
}

TEST_F(CommandLineTest, PrintsHelpAndVersionWithoutConfiguration)
{
    auto help = run({"--help"}, false);
    EXPECT_EQ(help.status, 0);
    EXPECT_NE(help.output.find("Usage:"), std::string::npos);
    auto version = run({"--version"}, false);
    EXPECT_EQ(version.status, 0);
    EXPECT_NE(version.output.find("symfind version:"), std::string::npos);
    EXPECT_EQ(run({}, false).status, 1);
}

TEST_F(CommandLineTest, RejectsInvalidDatabaseHeadersAndBlockRanges)
{
    const auto built = run({"-m", "build_db"});
    ASSERT_EQ(built.status, 0) << built.output;
    std::ifstream input(database, std::ios::binary);
    const std::string valid{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    ASSERT_GT(valid.size(), sizeof(Database::DatabaseHeader));
    Database::DatabaseHeader saved{};
    std::memcpy(&saved, valid.data(), sizeof(saved));
    auto check = [&](auto header, std::string_view message) {
        std::ofstream out(database, std::ios::binary);
        out.write(reinterpret_cast<const char *>(&header), sizeof(header));
        out.write(valid.data() + sizeof(header), valid.size() - sizeof(header));
        out.close();
        const auto result = run({"symfind_exported"});
        EXPECT_EQ(result.status, 1) << result.output;
        EXPECT_NE(result.output.find(message), std::string::npos) << result.output;
    };

    auto damaged = saved;
    damaged.magic = 0;
    check(damaged, "Bad magic");
    damaged = saved;
    damaged.version = 0;
    check(damaged, "Bad version");
    damaged = saved;
    damaged.conf_block_length = valid.size() + 1;
    check(damaged, "Invalid configuration block");
    damaged = saved;
    damaged.sym_index_hdr.symbol_index_compressed_offset = valid.size() + 1;
    check(damaged, "Block exceeds file size");
    damaged = saved;
    ++damaged.file_table_hdr.file_names_uncompressed_length;
    check(damaged, "Invalid compressed block size");
    damaged = saved;
    damaged.trigram_index_hdr.trigram_index_capacity = 3;
    check(damaged, "Invalid trigram index size");
    std::filesystem::resize_file(database, 1);
    const auto truncated = run({"symfind_exported"});
    EXPECT_EQ(truncated.status, 1);
    EXPECT_NE(truncated.output.find("Truncated header"), std::string::npos);
}

TEST_F(CommandLineTest, IncrementalBuildReusesUnchangedFilesAndReindexesChanges)
{
    std::filesystem::copy_file(SYMFIND_ELF_FIXTURE, scan_root / "removed.o");
    std::filesystem::copy_file(SYMFIND_ELF_FIXTURE, scan_root / "kept.o");
    auto build = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(build.status, 0) << build.output;
    EXPECT_NE(build.output.find("Reused 0 of 3"), std::string::npos);

    build = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(build.status, 0) << build.output;
    EXPECT_NE(build.output.find("Reused 3 of 3"), std::string::npos);

    std::filesystem::remove(scan_root / "removed.o");
    std::filesystem::copy_file(SYMFIND_UPDATED_ELF_FIXTURE, scan_root / "added.o");
    std::filesystem::copy_file(SYMFIND_UPDATED_ELF_FIXTURE,
                               scan_root / "fixture.o",
                               std::filesystem::copy_options::overwrite_existing);
    build = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(build.status, 0) << build.output;
    EXPECT_NE(build.output.find("Reused 1 of 3"), std::string::npos);

    const auto old = run({"symfind_exported"});
    ASSERT_EQ(old.status, 0) << old.output;
    EXPECT_NE(old.output.find("kept.o"), std::string::npos);
    EXPECT_EQ(old.output.find("removed.o"), std::string::npos);
    EXPECT_EQ(old.output.find("fixture.o"), std::string::npos);
    const auto updated = run({"symfind_updated"});
    ASSERT_EQ(updated.status, 0) << updated.output;
    EXPECT_NE(updated.output.find("fixture.o"), std::string::npos);
    EXPECT_NE(updated.output.find("added.o"), std::string::npos);
    EXPECT_EQ(updated.output.find("kept.o"), std::string::npos);
}

TEST_F(CommandLineTest, CanReadLegacyIndexAndRebuildItWithoutCachedFingerprints)
{
    ASSERT_EQ(run({"-m", "build_db"}).status, 0);
    Database::DatabaseHeader header{};
    {
        std::fstream file(database, std::ios::in | std::ios::out | std::ios::binary);
        ASSERT_TRUE(file.read(reinterpret_cast<char *>(&header), sizeof(header)));
        header.version = DATABASE_HEADER_LEGACY_VERSION_NUMBER;
        file.seekp(0);
        ASSERT_TRUE(file.write(reinterpret_cast<const char *>(&header), sizeof(header)));
    }
    const auto &trigrams = header.trigram_index_hdr;
    std::filesystem::resize_file(database,
                                 static_cast<std::uint64_t>(trigrams.trigram_postings_compressed_offset) +
                                     trigrams.trigram_postings_compressed_length);
    const auto legacy = run({"symfind_exported"});
    ASSERT_EQ(legacy.status, 0) << legacy.output;
    EXPECT_NE(legacy.output.find("fixture.o"), std::string::npos);
    const auto rebuilt = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(rebuilt.status, 0) << rebuilt.output;
    EXPECT_NE(rebuilt.output.find("Reused 0 of 1"), std::string::npos);
    const auto unchanged = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(unchanged.status, 0) << unchanged.output;
    EXPECT_NE(unchanged.output.find("Reused 1 of 1"), std::string::npos);
}

TEST_F(CommandLineTest, FailedPublicationLeavesDestinationAndRemovesTemporaryFile)
{
    std::filesystem::create_directory(database);
    std::ofstream(database / "marker") << "still there";
    const auto failed = run({"-m", "build_db"});
    EXPECT_EQ(failed.status, 1) << failed.output;
    EXPECT_NE(failed.output.find("Could not publish"), std::string::npos);
    EXPECT_TRUE(std::filesystem::exists(database / "marker"));
    for (const auto &entry : std::filesystem::directory_iterator(directory.path))
    {
        EXPECT_FALSE(entry.path().filename().string().starts_with("symbols.db.tmp."));
    }
}

TEST_F(CommandLineTest, DebugReportsRejectedElfInputsAndMissingScanDirectories)
{
    std::ofstream(scan_root / "invalid.o") << "ordinary text";
    auto free_run = run({"-m", "free_run", "--debug", "symfind_exported"});
    ASSERT_EQ(free_run.status, 0) << free_run.output;
    EXPECT_NE(free_run.output.find("fixture.o"), std::string::npos);
    EXPECT_NE(free_run.output.find("DEBUG: Parsing " + (scan_root / "invalid.o").string()), std::string::npos);
    auto build = run({"-m", "build_db", "--debug"});
    ASSERT_EQ(build.status, 0) << build.output;
    EXPECT_NE(build.output.find("DEBUG: Parsing " + (scan_root / "invalid.o").string()), std::string::npos);
    const auto missing = run({"-m", "free_run", "-s", (scan_root / "missing").string(), "symfind_exported"});
    EXPECT_EQ(missing.status, 1);
    EXPECT_NE(missing.output.find("Filesystem scan failed"), std::string::npos);
}

} // namespace SymFind
