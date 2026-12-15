#include <gtest/gtest.h>

#include <fstream>

#include <symfind/config/Config.h>

#include "TestDirectory.h"

namespace SymFind
{

class ConfigTest : public testing::Test
{
protected:
    std::string write_config(std::string_view text)
    {
        const auto path = directory.path / "symfind.conf";
        std::ofstream(path) << text;
        return path.string();
    }

    SymFind::Test::Directory directory;
    ConfigParser conf;
    std::string error;
};

TEST_F(ConfigTest, UsesDefaultsForAnEmptyObject)
{
    ASSERT_TRUE(conf.parse(write_config("{}"), &error)) << error;
    EXPECT_EQ(conf.get_database_path(), DATABASE_DEFAULT_PATH);
    EXPECT_EQ(conf.get_database_scan_path(), DATABASE_DEFAULT_SCAN_ROOT_PATH);
    EXPECT_FALSE(conf.get_prune_bind_mounts());
    EXPECT_FALSE(conf.get_debug_pruning());
}

TEST_F(ConfigTest, ReadsPathsBooleansAndWhitespaceSeparatedPruningLists)
{
    ASSERT_TRUE(conf.parse(write_config(R"({
        // comments are supported
        "database_path": "/tmp/symbols.db",
        "database_scan_path": "/usr/lib",
        "prune_bind_mounts": "TrUe",
        "debug_pruning": "false",
        "prunefs": " ext4\tproc  tmpfs ",
        "prunepaths": " /proc  /sys",
        "prunenames": ".git cache "
    })"),
                           &error))
        << error;
    EXPECT_EQ(conf.get_database_path(), "/tmp/symbols.db");
    EXPECT_EQ(conf.get_database_scan_path(), "/usr/lib");
    EXPECT_TRUE(conf.get_prune_bind_mounts());
    EXPECT_FALSE(conf.get_debug_pruning());
    EXPECT_EQ(conf.get_prune_fs(), (std::vector<std::string>{"EXT4", "PROC", "TMPFS"}));
    EXPECT_EQ(conf.get_prune_paths(), (std::vector<std::string>{"/proc", "/sys"}));
    EXPECT_EQ(conf.get_prune_names(), (std::vector<std::string>{".git", "cache"}));
    EXPECT_NE(conf.get_conf_block().find(std::string_view("/tmp/symbols.db\0\0", 17)), std::string::npos);
}

TEST_F(ConfigTest, ReportsMissingAndMalformedFiles)
{
    EXPECT_FALSE(conf.parse((directory.path / "absent").string(), nullptr));
    EXPECT_FALSE(conf.parse(write_config("{"), &error));
    EXPECT_FALSE(error.empty());
}

TEST_F(ConfigTest, ValidatesKeysTypesAndBooleanValues)
{
    for (auto input : {"[]",
                       R"({"unknown": "value"})",
                       R"({"prunenames": []})",
                       R"({"prune_bind_mounts": "maybe"})",
                       R"({"debug_pruning": "maybe"})"})
    {
        error.clear();
        EXPECT_FALSE(conf.parse(write_config(input), &error)) << input;
        EXPECT_FALSE(error.empty());
    }
}

TEST_F(ConfigTest, FailedReloadPreservesPreviousSettingsAndSuccessfulReloadReplacesThem)
{
    ASSERT_TRUE(conf.parse(write_config(R"({"debug_pruning": "true", "prunenames": ".git"})"), &error));
    auto block = conf.get_conf_block();
    EXPECT_FALSE(conf.parse(write_config(R"({"debug_pruning": "false", "prune_bind_mounts": "invalid"})"), nullptr));
    EXPECT_TRUE(conf.get_debug_pruning());
    EXPECT_EQ(conf.get_conf_block(), block);
    ASSERT_TRUE(conf.parse(write_config("{}"), nullptr));
    EXPECT_FALSE(conf.get_debug_pruning());
    EXPECT_TRUE(conf.get_prune_names().empty());
    conf.set_database_scan_path("/tmp/fixture");
    EXPECT_NE(conf.get_conf_block().find("/tmp/fixture"), std::string::npos);
}

TEST_F(ConfigTest, JsonItemsRetainTheirParsedTypes)
{
    JsonParser json(
        write_config(R"({"array": [], "boolean": true, "float": 3.2, "integer": 3, "null": null, "string": "value"})"));
    ASSERT_TRUE(json.parse(&error)) << error;
    EXPECT_TRUE(json.is_structured());
    EXPECT_TRUE(json.is_object());
    std::size_t visited = 0;
    for (const auto &item : json.items())
    {
        ++visited;
        const auto value = item.value();
        EXPECT_FALSE(value.is_binary());
        EXPECT_FALSE(value.is_discarded());
        if (item.key() == "array")
            EXPECT_TRUE(value.is_array());
        if (item.key() == "boolean")
            EXPECT_TRUE(value.is_boolean());
        if (item.key() == "float")
            EXPECT_TRUE(value.is_number() && value.is_number_float());
        if (item.key() == "integer")
            EXPECT_TRUE(value.is_number_integer() && value.is_number_unsigned());
        if (item.key() == "null")
            EXPECT_TRUE(value.is_null());
        if (item.key() == "string")
            EXPECT_TRUE(value.is_string() && value.is_primitive());
    }
    EXPECT_EQ(visited, 6U);
}

} // namespace SymFind
