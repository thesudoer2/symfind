#include <iostream>
#include <format>
#include <string>

#include <cstdlib>

#include <symfind/config/Config.h>
#include <symfind/config/OptionParser.h>
#include <symfind/core/DictionaryBuilder.h>
#include <symfind/core/StringComparator.h>
#include <symfind/core/Symbol.h>
#include <symfind/core/SymFinder.h>
#include <symfind/database/Database.h>
#include <symfind/database/DatabaseBuilder.h>
#include <symfind/database/DatabaseReader.h>
#include <symfind/filesystem/FSScanner.h>
#include <symfind/utils/Timer.h>

#define PROGRAM_NAME "symfind"

namespace
{

// -----------------------------------------------------------------------------
// Variables & Types
// -----------------------------------------------------------------------------

#ifdef DEFAULT_CONFIG_PATH
constexpr const char *config_path = DEFAULT_CONFIG_PATH;
#else
constexpr const char *config_path("/etc/symfind/symfind.conf");
#endif

void print_elapsed_time(std::string duration)
{
    std::cout << std::format("{}Elapsed Time:{} {}\n",
        COLOR_CYAN,
        COLOR_RESET,
        duration
    );
}

} // namespace


int main(int argc, char **argv)
{
    // Start timer
    SymFind::Timer timer;
    timer.start();

    // Parse user input options
    SymFind::ProgramOptions options;
    if (!parse_arguments(argc, argv, options))
    {
        SymFind::print_help(PROGRAM_NAME);
        return EXIT_FAILURE;
    }

    if (options.print_help)
    {
        SymFind::print_help(PROGRAM_NAME);
        return EXIT_SUCCESS;
    }

    if (options.show_version)
    {
        SymFind::show_version(PROGRAM_NAME);
        return EXIT_SUCCESS;
    }

    // Parse configuration file
    std::string err_msg;
    auto config_parser = std::make_shared<SymFind::ConfigParser>();
    bool parse_res = config_parser->parse(options.config_file.empty() ? config_path : options.config_file, &err_msg);

    if (!parse_res)
    {
        std::cerr << "Parsing configuration failed: " << err_msg << '\n';
        return 1;
    }

    // Override some configurations if user has entered equivalent option
    if (!options.scan_root_path.empty())
    {
        config_parser->set_database_scan_path(options.scan_root_path);
    }

    SymFind::StringComparatorPtr comparator;
    if (options.running_method != SymFind::RunningMethod_BUILD_DB)
    {
        if (options.search_type == SymFind::StringComparatorType_REGEX)
        {
            auto regex = std::make_unique<SymFind::Re2RegexStringComparator>(
                options.symbol, SymFind::Re2RegexStringComparator::Input::Pattern);
            if (!regex->is_valid())
            {
                std::cerr << "Invalid regular expression: " << options.symbol << '\n';
                return EXIT_FAILURE;
            }
            comparator = std::move(regex);
        }
        else
        {
            comparator = SymFind::make_string_comparator(options.search_type, options.symbol);
        }
    }

    if (options.running_method == SymFind::RunningMethod_READ_DB)
    {
        auto ignore_entry = [&](const SymFind::SymbolEntryView &entry) {
            return !database_reader_entry_should_be_stored(entry, options.visibility, *comparator);
        };
        auto results = SymFind::DatabaseReader::find_symbol_references(
            config_parser, options.symbol, ignore_entry, &err_msg, options.search_type);
        if (!results)
        {
            std::cerr << err_msg << '\n';
            return EXIT_FAILURE;
        }
        SymFind::DatabaseReader::print_symbol_lookup_results(*results);
        print_elapsed_time(timer.duration());
        return EXIT_SUCCESS;
    }

    SymFind::BindMount::InstancePtr bind_mount;
    if (config_parser->get_prune_bind_mounts())
    {
        SymFind::BindMount::init(config_parser);
        bind_mount = SymFind::BindMount::getInstancePtr();
    }
    auto dict_builder = std::make_shared<SymFind::DictionaryBuilder>();
    SymFind::FSScanner fsscanner(config_parser, std::move(bind_mount), dict_builder);
    if (auto [scanned, scan_error] = fsscanner.scan(); !scanned)
    {
        std::cerr << "Filesystem scan failed: " << scan_error << '\n';
        return EXIT_FAILURE;
    }

    if (options.running_method == SymFind::RunningMethod_BUILD_DB)
    {
        SymFind::DatabaseBuilder db_builder(config_parser, fsscanner, dict_builder);
        bool build_res = db_builder.build(&err_msg);
        if (!build_res)
        {
            std::cout << err_msg << '\n';
            return 1;
        }

        std::cout << "Database created successfully!\n";
        print_elapsed_time(timer.duration());
    }
    else
    {
        auto ignore_symbol = [&](const SymFind::SymbolEntry &entry) {
            return !symfinder_symbol_should_be_stored(entry, options.visibility, *comparator);
        };
        auto demangling = options.demangle ? SymFind::Demangling::Enabled : SymFind::Demangling::Disabled;
        SymFind::SymFinder symfinder(config_parser, fsscanner, ignore_symbol, demangling);
        print_elapsed_time(timer.duration());
    }

    return 0;
}
