#pragma once

#include <vector>

#include <robin_hood.h>

#include <ankerl/unordered_dense.h>

#include <symfind/config/Config.h>
#include <symfind/database/Database.h>
#include <symfind/database/DatabaseBuilderUtils.h>
#include <symfind/core/DictionaryBuilder.h>
#include <symfind/filesystem/FSScanner.h>
#include <symfind/utils/Global.h>
#include <symfind/utils/NoCopy.h>
#include <symfind/utils/NoMove.h>
#include <symfind/core/Symbol.h>

namespace SymFind
{

class DatabaseBuilder final : NoCopy, NoMove
{
public:
    DatabaseBuilder(ConfigParserPtr conf, const FSScanner &fsscanner, DictionaryBuilderPtr dict_builder_ptr,
                    bool verbose = false) noexcept;

    bool build(std::string* err_msg) noexcept;

private:
    static bool store_db(const FSScanner &fsscanner,
                         ConfigParserPtr conf,
                         const HashMap &symtable,
                         const std::vector<FileFingerprint> &fingerprints,
                         DictionaryBuilderPtr dict_builder,
                         const std::string &db_path,
                         std::string *err_msg = nullptr) noexcept;

    [[nodiscard]] std::vector<bool> reuse_existing(const std::vector<std::string> &paths,
                                                   const std::vector<FileFingerprint> &fingerprints,
                                                   HashMap &symbols) const;

    void merge_symtables(HashMapList &symtables, HashMap &merged_symtable) noexcept;

private: // NOLINT(readability-redundant-access-specifiers)
    ConfigParserPtr _conf;
    const FSScanner &_fsscanner;

    DictionaryBuilderPtr _dict_builder_ptr;
    bool _verbose;
    std::uint64_t symbol_name_samples{};
};

} // namespace SymFind
