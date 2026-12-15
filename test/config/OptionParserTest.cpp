#include <gtest/gtest.h>

#include <symfind/config/OptionParser.h>

namespace SymFind
{

bool parse_options(ProgramOptions &options, std::initializer_list<std::string> arguments)
{
    std::vector<std::string> owned{"symfind"};
    owned.insert(owned.end(), arguments);
    std::vector<char *> argv;
    for (auto &arg : owned)
    {
        argv.push_back(arg.data());
    }
    return parse_arguments(static_cast<int>(argv.size()), argv.data(), options);
}

TEST(OptionParserTest, DefaultsToDefinedExactDatabaseLookup)
{
    ProgramOptions options;
    ASSERT_TRUE(parse_options(options, {"malloc"}));
    EXPECT_EQ(options.running_method, RunningMethod_READ_DB);
    EXPECT_EQ(options.search_type, StringComparatorType_DEFAULT);
    EXPECT_EQ(options.visibility, SymbolDefinitionToPrint_ONLYDEFINED);
    EXPECT_EQ(options.symbol, "malloc");
}

TEST(OptionParserTest, AcceptsFreeRunWithDebugConfigurationAndRegex)
{
    ProgramOptions options;
    ASSERT_TRUE(parse_options(
        options,
        {"-m", "free_run", "-s", "/tmp", "--config", "my.conf", "-d", "-r", "--symbol-visibility", "both", "^sym"}));
    EXPECT_EQ(options.running_method, RunningMethod_FREE_RUN);
    EXPECT_EQ(options.scan_root_path, "/tmp");
    EXPECT_EQ(options.config_file, "my.conf");
    EXPECT_TRUE(options.debug_mode);
    EXPECT_EQ(options.search_type, StringComparatorType_REGEX);
    EXPECT_EQ(options.visibility, SymbolDefinitionToPrint_SHOWFULL);
}

TEST(OptionParserTest, HandlesBuildModeHelpVersionAndFuzzyShortcut)
{
    ProgramOptions build;
    EXPECT_TRUE(parse_options(build, {"--running-method", "build_db", "--fuzz", "--symbol-visibility", "runtime"}));
    EXPECT_EQ(build.running_method, RunningMethod_BUILD_DB);
    EXPECT_EQ(build.search_type, StringComparatorType_FUZZY);
    EXPECT_EQ(build.visibility, SymbolDefinitionToPrint_ONLYRUNTIME);

    ProgramOptions help;
    EXPECT_TRUE(parse_options(help, {"-h"}));
    EXPECT_TRUE(help.print_help);
    ProgramOptions version;
    EXPECT_TRUE(parse_options(version, {"--version"}));
    EXPECT_TRUE(version.show_version);
}

TEST(OptionParserTest, RejectsInvalidAndIncompleteArguments)
{
    for (const auto arguments : {std::initializer_list<std::string>{},
                                 {"-m"},
                                 {"-m", "other"},
                                 {"--config"},
                                 {"-s"},
                                 {"--search-type"},
                                 {"--search-type", "x"},
                                 {"--symbol-visibility"},
                                 {"--symbol-visibility", "x"},
                                 {"-m", "read_db", "-m", "read_db"},
                                 {"x", "y"},
                                 {"--unknown"},
                                 {"--debug"}})
    {
        ProgramOptions options;
        EXPECT_FALSE(parse_options(options, arguments));
    }
}

TEST(OptionParserTest, RecognizesNamedSearchModesAndLegacyVisibilityAliases)
{
    EXPECT_EQ(parse_search_type("default"), StringComparatorType_DEFAULT);
    EXPECT_EQ(parse_search_type("regex"), StringComparatorType_REGEX);
    EXPECT_EQ(parse_search_type("fuzzy"), StringComparatorType_FUZZY);
    EXPECT_EQ(parse_visibility("only_defined"), SymbolDefinitionToPrint_ONLYDEFINED);
    EXPECT_EQ(parse_visibility("only_runtime"), SymbolDefinitionToPrint_ONLYRUNTIME);
    EXPECT_EQ(parse_visibility("show_both"), SymbolDefinitionToPrint_SHOWFULL);
    ProgramOptions options;
    EXPECT_TRUE(parse_options(options, {"--scan-path", "/ignored-in-read-mode", "malloc"}));
    EXPECT_TRUE(options.scan_root_path.empty());
}

} // namespace SymFind
