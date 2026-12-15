#include <gtest/gtest.h>

#include <algorithm>
#include <ctime>
#include <fstream>
#include <set>

#include <sys/mman.h>
#include <sys/stat.h>

#include <nlohmann/json.hpp>

#include <symfind/filesystem/BindMount.h>
#include <symfind/filesystem/DirWrapper.h>
#include <symfind/filesystem/FSScanner.h>
#include <symfind/filesystem/FSUtils.h>
#include <symfind/filesystem/FileWrapper.h>
#include <symfind/filesystem/MemoryMapFile.h>

#include "TestDirectory.h"

namespace SymFind
{

namespace fs = std::filesystem;

TEST(FileWrapperTest, ReadsWritesAndReopensWithoutStaleState)
{
    SymFind::Test::Directory directory;
    auto path = (directory.path / "content").string();
    FileWrapper file(path, "wb+");
    ASSERT_TRUE(file);
    EXPECT_FALSE(file != true);
    EXPECT_EQ(file.get_file_path(), path);
    EXPECT_NE(file.get_cfp(), nullptr);
    ASSERT_TRUE(FileWrapper::write(file, "abcdef", 6, 0));
    ASSERT_TRUE(FileWrapper::write(file, "XY", 2, 2));
    ASSERT_TRUE(FileWrapper::seek(file, 3, SEEK_SET));
    EXPECT_EQ(FileWrapper::tellp(file).value(), 3U);
    EXPECT_EQ(FileWrapper::get_file_size(file).value(), 6U);
    char content[6]{};
    ASSERT_TRUE(FileWrapper::read(file, content, sizeof(content), 0));
    EXPECT_EQ(std::string_view(content, sizeof(content)), "abXYef");
    EXPECT_FALSE(FileWrapper::read(file, content, sizeof(content), 4));
    file.close();
    EXPECT_FALSE(file);
    EXPECT_FALSE(file.get_fd());
    EXPECT_FALSE(FileWrapper::read(file, content, 1, 0));
    EXPECT_FALSE(FileWrapper::write(file, "x", 1, 0));
    EXPECT_FALSE(FileWrapper::seek(file, 0, SEEK_SET));
    EXPECT_FALSE(FileWrapper::tellp(file));
    EXPECT_FALSE(FileWrapper::get_file_size(file));
    ASSERT_TRUE(file.open(path, "r"));
    EXPECT_FALSE(FileWrapper::write(file, "x", 1, 0));
    EXPECT_NE(file.get_errno(), 0);
}

TEST(MappedFileTest, ReleasesMappingAndCanRecoverFromFailedReopen)
{
    SymFind::Test::Directory directory;
    const auto existing = (directory.path / "mapped").string();
    const auto empty = (directory.path / "empty").string();
    std::ofstream(existing) << "mapped contents";
    std::ofstream{empty};
    const std::byte *address{};
    {
        MappedFile file;
        EXPECT_FALSE(file);
        std::string error;
        ASSERT_TRUE(file.open(existing, &error)) << error;
        EXPECT_FALSE(file != true);
        EXPECT_EQ(file.size(), 15U);
        EXPECT_EQ(std::string_view(reinterpret_cast<const char *>(file.data()), file.size()), "mapped contents");
        EXPECT_FALSE(file.open(empty, &error));
        EXPECT_FALSE(error.empty());
        EXPECT_FALSE(file);
        EXPECT_EQ(file.size(), 0U);
        EXPECT_EQ(file.data(), nullptr);
        ASSERT_TRUE(file.open(existing));
        address = file.data();
    }
    unsigned char resident{};
    errno = 0;
    EXPECT_EQ(::mincore(const_cast<std::byte *>(address), 1, &resident), -1);
    EXPECT_EQ(errno, ENOMEM);
}

TEST(DirWrapperTest, IteratesAndResolvesChildWithMoveAndReopen)
{
    SymFind::Test::Directory directory;
    fs::create_directory(directory.path / "child");
    std::ofstream(directory.path / "entry") << "hello";
    DirWrapper parent(directory.path.string());
    ASSERT_TRUE(parent);
    EXPECT_FALSE(parent != true);
    EXPECT_EQ(parent.get_dir_path(), directory.path.string());
    EXPECT_NE(parent.get_cdp(), nullptr);
    DirWrapper child;
    ASSERT_TRUE(child.open("child", parent.get_fd().value()));
    ASSERT_TRUE(child.get_parent_stat());
    ASSERT_TRUE(parent.get_stat());
    EXPECT_EQ(child.get_parent_stat()->st_ino, parent.get_stat().value()->st_ino);
    EXPECT_EQ(DirWrapper::get_dev_from_stat(*parent.get_stat().value()), child.get_parent_stat()->st_dev);

    std::set<std::string> entries;
    for (auto it = parent.begin(); it != parent.end(); it++)
    {
        entries.insert(it->d_name);
    }
    EXPECT_TRUE(entries.contains("child"));
    EXPECT_TRUE(entries.contains("entry"));
    parent.rewind();
    EXPECT_NE(parent.read(), nullptr);

    DirWrapper moved(std::move(child));
    EXPECT_TRUE(moved);
    EXPECT_FALSE(child);
    moved.close();
    EXPECT_FALSE(moved);
    EXPECT_EQ(moved.read(), nullptr);
    EXPECT_FALSE(moved.get_stat());
    EXPECT_FALSE(moved.get_parent_stat());
    EXPECT_FALSE(moved.open((directory.path / "entry").string()));
    EXPECT_NE(moved.get_errno(), 0);
}

TEST(DirWrapperTest, UsesNewerDirectoryTimestampAndFlagsRecentChanges)
{
    struct stat status{};
    status.st_ctim = {12, 45};
    status.st_mtim = {24, 50};
    const auto old = DirWrapper::get_dirtime_from_stat(status);
    EXPECT_EQ(old.sec, 24);
    EXPECT_EQ(old.nsec, 50);
    status.st_mtim = {std::time(nullptr) + 60, 0};
    const auto recent = DirWrapper::get_dirtime_from_stat(status);
    EXPECT_EQ(recent.sec, unknown_dir_time.sec);
    EXPECT_EQ(recent.nsec, unknown_dir_time.nsec);
}

TEST(FSUtilsTest, HandlesNumericVersionsAndPathOrdering)
{
    EXPECT_TRUE(FSHelper::filename_has_extension("lib.so", ".so"));
    EXPECT_TRUE(FSHelper::filename_has_extension("lib.so.2.17", ".so"));
    EXPECT_FALSE(FSHelper::filename_has_extension("lib.so.2.gz", ".so"));
    EXPECT_FALSE(FSHelper::filename_has_extension("lib.so..2", ".so"));
    EXPECT_FALSE(FSHelper::filename_has_extension("lib.so_", ".so"));
    EXPECT_FALSE(FSHelper::filename_has_extension("", ".so"));
    EXPECT_FALSE(FSHelper::filename_has_extension("plain", ""));
    EXPECT_TRUE(FSHelper::filename_has_any_of_extensions("fixture.o", {".so", ".o"}));

    std::vector<std::string> paths{"/x.y", "/x/z", "/x", "/a"};
    FSHelper::string_list_dir_path_sort(paths);
    EXPECT_EQ(paths, (std::vector<std::string>{"/a", "/x", "/x/z", "/x.y"}));
    std::size_t next = 0;
    EXPECT_TRUE(FSHelper::string_list_contains_dir_path(paths, next, "/x"));
    EXPECT_EQ(next, 2U);
    EXPECT_FALSE(FSHelper::string_list_contains_dir_path(paths, next, "/missing"));
    EXPECT_FALSE(FSHelper::filesystem_is_excluded({"PROC"}, "/path-that-is-not-mounted"));
    EXPECT_TRUE(FSHelper::filesystem_is_excluded({"PROC"}, "/proc"));
}

TEST(BindMountTest, ParsesEscapesPrunesDescendantsAndAllowsUnorderedQueries)
{
    SymFind::Test::Directory directory;
    const auto mountinfo = directory.path / "mountinfo";
    std::ofstream(mountinfo) << R"(1 0 0:1 / / rw - ext4 /dev/base rw
2 1 0:1 /data /with\040space rw shared:10 - ext4 /dev/base rw
3 1 0:1 / /duplicate rw - ext4 /dev/base rw
4 1 0:2 / /excluded rw - tmpfs tmpfs rw
5 4 0:1 /x /excluded/child rw - ext4 /dev/base rw
6 1 0:3 /opt /other rw - ext4 /dev/other rw
7 1 0:3 /optional /prefix rw - ext4 /dev/other rw
)";
    auto conf = std::make_shared<ConfigParser>();
    auto config = directory.path / "config";
    std::ofstream(config) << R"({"debug_pruning": "true", "prunefs": "tmpfs"})";
    ASSERT_TRUE(conf->parse(config.string(), nullptr));
    BindMount bind(conf, mountinfo.string());
    EXPECT_FALSE(bind.is_bind_mount("/absent"));
    EXPECT_TRUE(bind.is_bind_mount("/with space"));
    EXPECT_TRUE(bind.is_bind_mount("/duplicate"));
    EXPECT_TRUE(bind.is_bind_mount("/with space"));
    EXPECT_FALSE(bind.is_bind_mount("/excluded/child"));
    EXPECT_FALSE(bind.is_bind_mount("/prefix"));
    EXPECT_FALSE(BindMount(conf, (directory.path / "missing").string()).is_bind_mount("/duplicate"));
}

TEST(FSScannerTest, RescansWithoutDuplicatesAndHonorsBothPruningLists)
{
    SymFind::Test::Directory directory;
    const auto root = directory.path / "root";
    for (auto subdir : {"keep", "skip-name", "skip-path"})
    {
        fs::create_directories(root / subdir);
        std::ofstream(root / subdir / "fixture.o") << "fixture";
    }
    std::ofstream(root / "lib.so.1") << "fixture";
    std::ofstream(root / "ignore.txt") << "ignored";
    fs::create_symlink(root / "lib.so.1", root / "symlink.so");
    ASSERT_EQ(::mkfifo((root / "pipe.o").c_str(), 0600), 0);
    auto config = directory.path / "config";
    std::ofstream(config) << nlohmann::json{{"prunenames", "skip-name"},
                                            {"debug_pruning", "true"},
                                            {"prunepaths", (root / "skip-path").string()}};
    auto conf = std::make_shared<ConfigParser>();
    ASSERT_TRUE(conf->parse(config.string(), nullptr));
    conf->set_database_scan_path(root.string());
    FSScanner scanner(conf, nullptr, std::make_shared<DictionaryBuilder>());
    const std::set<std::string> expected{(root / "keep" / "fixture.o").string(), (root / "lib.so.1").string()};
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        auto [ok, error] = scanner.scan();
        ASSERT_TRUE(ok) << error;
        std::set<std::string> files;
        for (auto &file : scanner.get_found_files())
        {
            files.insert(scanner.get_file_info_full_path(file));
        }
        EXPECT_EQ(files, expected);
        EXPECT_EQ(files.size(), scanner.get_found_files().size());
    }
    conf->set_database_scan_path((root / "missing").string());
    EXPECT_FALSE(scanner.scan().first);
    EXPECT_TRUE(scanner.get_found_files().empty());
}

TEST(FSScannerStringCacheTest, DeduplicatesAndRejectsUnknownIds)
{
    FSScanner::StringCache cache;
    const auto first = cache.store_string("/first");
    EXPECT_EQ(cache.store_string("/first"), first);
    EXPECT_NE(cache.store_string("/second"), first);
    EXPECT_EQ(cache.get_string(first), "/first");
    EXPECT_TRUE(cache.get_string(100).empty());
}

TEST(FSScannerTest, TreatsARecognizedBindMountAsPruned)
{
    SymFind::Test::Directory directory;
    const auto root = directory.path / "root";
    fs::create_directory(root);
    std::ofstream(root / "hidden.o") << "ignored";
    const auto mountinfo = directory.path / "mountinfo";
    std::ofstream(mountinfo) << "1 0 0:1 / / rw - ext4 /dev/base rw\n"
                             << "2 1 0:1 /alias " << root.string() << " rw - ext4 /dev/base rw\n";
    const auto config = directory.path / "config";
    std::ofstream(config) << R"({"debug_pruning": "true", "prune_bind_mounts": "true"})";
    auto conf = std::make_shared<ConfigParser>();
    ASSERT_TRUE(conf->parse(config.string(), nullptr));
    conf->set_database_scan_path(root.string());
    FSScanner scanner(conf, std::make_shared<BindMount>(conf, mountinfo.string()), nullptr);
    const auto [ok, error] = scanner.scan();
    ASSERT_TRUE(ok) << error;
    EXPECT_TRUE(scanner.get_found_files().empty());
}

} // namespace SymFind
